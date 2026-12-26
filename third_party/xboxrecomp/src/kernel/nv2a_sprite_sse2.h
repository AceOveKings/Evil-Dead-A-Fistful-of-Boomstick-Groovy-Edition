/* SSE2 span shader for the one-stage, clamped DXT5 sprite pipeline.
 * The push-buffer thread owns the cache. Workers read it until the draw joins. */
#include <emmintrin.h>
#define SPRITE_DIM 512
typedef struct {
    uint32_t address, width, height;
    uint8_t compressed[SPRITE_DIM * SPRITE_DIM];
    uint32_t pixels[SPRITE_DIM * SPRITE_DIM];
} SpriteTexture;
static SpriteTexture sprite_textures[4];
static unsigned sprite_next;
static const SpriteTexture *sprite_current;

static const SpriteTexture *sprite_texture_for_batch(const XfTri *tri)
{
    const Texture *t = &s_gpu.texs[0];
    const Nv2aCombiner *r = &s_gpu.rc;
    int bilinear, aniso;
    tex_filter_config(&bilinear, &aniso);
    if (!tri->use_rc || !t->valid || t->color != 0x0f || t->cube ||
        t->addr_u != 3 || t->addr_v != 3 || aniso ||
        (!bilinear && ((t->filter >> 24) & 15) != 2 &&
         ((t->filter >> 16) & 255) != 2 && ((t->filter >> 16) & 255) != 4 &&
         ((t->filter >> 16) & 255) != 6) ||
        r->stage_program != 1 || r->control != 0x11101 ||
        r->final0 != 0x0e || r->final1 != 0x1c80 ||
        r->color_icw[0] != 0xc8c10000 || r->alpha_icw[0] != 0xd8d11010 ||
        r->color_ocw[0] != 0xc0 || r->alpha_ocw[0] != 0xc0 ||
        tri->bpp != 4 || s_swz_on || s_pixel_stats_enabled ||
        !s_gpu.blend_enable || s_gpu.blend_sfactor != 0x302 ||
        s_gpu.blend_dfactor != 0x303 || (s_gpu.blend_equation && s_gpu.blend_equation != 0x8006) ||
        s_gpu.color_mask != 0x01010101 || s_gpu.depth_mask || s_gpu.alpha_test ||
        s_gpu.zpass_enable || !t->width || !t->height ||
        t->width > SPRITE_DIM || t->height > SPRITE_DIM)
        return NULL;
    uint32_t bytes = ((t->width + 3) / 4) * ((t->height + 3) / 4) * 16;
    if (t->offset < XBOX_CONTIG_BASE ||
        (uint64_t)t->offset + bytes > (uint64_t)XBOX_CONTIG_BASE + XBOX_CONTIG_SIZE ||
        !guest_span_ok(t->offset, bytes))
        return NULL;
    const uint8_t *src = tri->mem + t->offset;
    uintptr_t dest = (uintptr_t)s_surface, source = (uintptr_t)src;
    if (source < dest + (uint64_t)s_gpu.pitch * (s_gpu.clip_y + s_gpu.clip_h) &&
        dest < source + bytes)
        return NULL;
    SpriteTexture *entry = NULL;
    for (unsigned i = 0; i < 4; i++) {
        SpriteTexture *candidate = &sprite_textures[i];
        if (candidate->address == t->offset && candidate->width == t->width &&
            candidate->height == t->height) {
            if (!memcmp(candidate->compressed, src, bytes))
                return candidate;
            entry = candidate;
            break;
        }
    }
    if (!entry) entry = &sprite_textures[sprite_next++ % 4];
    entry->address = t->offset;
    entry->width = t->width;
    entry->height = t->height;
    memcpy(entry->compressed, src, bytes);
    for (unsigned y = 0; y < t->height; y++)
        for (unsigned x = 0; x < t->width; x++)
            d3d8_dxt_decode_texel(entry->compressed, t->color, x, y, t->width,
                                  &entry->pixels[y * t->width + x]);
    return entry;
}

static int sprite_affine(const XfTri *tri)
{
    const Nv2aVshOutput *vertices[3] = {tri->va, tri->vb, tri->vc};
    for (int k = 0; k < 3; k++) {
        const Nv2aVshOutput *v = vertices[k];
        if (v->d1[0] || v->d1[1] || v->d1[2] ||
            v->tex[0][3] != tri->va->tex[0][3] ||
            v->pos[2] != tri->a[2]) return 0;
    }
    return 1;
}

static inline __m128 sprite_channels(uint32_t bgra)
{
    __m128i bytes = _mm_cvtsi32_si128((int)bgra);
    __m128i zero = _mm_setzero_si128();
    return _mm_cvtepi32_ps(_mm_unpacklo_epi16(_mm_unpacklo_epi8(bytes, zero), zero));
}

/* Work in byte units until tinting; retain the reference sampler's 8-bit
 * fractional weights and the existing blend's round-to-nearest rule. */
static void sprite_span(const XfTri *tri, int y, int x0, int x1, XfCount *cnt,
                        float u, float v, float du, float dv, __m128 tint)
{
    const SpriteTexture *tex = sprite_current;
    int width = (int)tex->width, height = (int)tex->height;
    uint32_t *row = (uint32_t *)(s_surface + (size_t)y * s_gpu.pitch);
    const float *depth = tri->zb && s_gpu.depth_test ? tri->zb + (size_t)y * NV_ZBUF_W : NULL;
    for (int x = x0; x < x1; x++, u += du, v += dv) {
        if (depth && !depth_pass(tri->a[2], depth[x])) {
            cnt->depth_fail++;
            continue;
        }
        cnt->pixels++;
        float fx = fminf(fmaxf(u, 0), (float)(width - 1));
        float fy = fminf(fmaxf(v, 0), (float)(height - 1));
        int ix = (int)fx, iy = (int)fy;
        int right = ix + 1 < width;
        int below = iy + 1 < height ? width : 0;
        const uint32_t *p = tex->pixels + iy * width + ix;
        uint32_t c00 = p[0], c10 = p[right], c01 = p[below], c11 = p[below + right];
        if (!((c00 | c10 | c01 | c11) >> 24))
            continue;
        __m128 src = sprite_channels(c00);
        if (c00 != c10 || c00 != c01 || c00 != c11) {
            __m128 wx = _mm_set1_ps((int)((fx - ix) * 256 + .5f) / 256.0f);
            __m128 wy = _mm_set1_ps((int)((fy - iy) * 256 + .5f) / 256.0f);
            __m128 bottom = sprite_channels(c01);
            src = _mm_add_ps(src, _mm_mul_ps(wx, _mm_sub_ps(sprite_channels(c10),src)));
            bottom = _mm_add_ps(bottom, _mm_mul_ps(wx, _mm_sub_ps(sprite_channels(c11),bottom)));
            src = _mm_add_ps(src, _mm_mul_ps(wy, _mm_sub_ps(bottom, src)));
        }
        __m128i rgba = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(src,tint),_mm_set1_ps(.5f)));
        int alpha = _mm_cvtsi128_si32(_mm_shuffle_epi32(rgba, 0xff));
        if (!alpha) continue;
        __m128i color = _mm_packs_epi32(rgba,rgba);
        if (alpha < 255) {
            __m128i dst = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)row[x]), _mm_setzero_si128());
            __m128i sum = _mm_add_epi16(_mm_mullo_epi16(color,_mm_set1_epi16((short)alpha)),
                                        _mm_mullo_epi16(dst,_mm_set1_epi16((short)(255-alpha))));
            sum = _mm_add_epi16(sum, _mm_set1_epi16(128));
            color = _mm_srli_epi16(_mm_add_epi16(sum,_mm_srli_epi16(sum,8)),8);
        }
        row[x] = (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(color,color));
    }
}

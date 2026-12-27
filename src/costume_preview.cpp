#include "costume_preview.h"
#include "bc1.h"
#include "ash_forelock.h"
#include "wardrobe_detail.h"
#include "museum_gallery.h"
#include <sstream>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <vector>

namespace {
struct Vertex {
    float x, y, z, nx, ny, nz, u, v;
    uint8_t joint[3], weight[3], padding[2];
};
static_assert(sizeof(Vertex) == 40);
using Palette = std::array<std::array<float, 12>, 40>;
struct Projected {
    float x, y, z, light, u, v, gloss=0;
    std::array<float,3> reflection{};
};
std::array<float,3> reflectedBackdrop(const PreviewBackdrop &backdrop,float rx,float ry) {
    // Only the central part of the view belongs to the set. Soften the sample
    // over a small footprint, retaining the colors of nearby scenery.
    int x=int((.5f+.40f*std::min(1.f,std::max(-1.f,rx)))*backdrop.width);
    int y=int((.48f-.33f*std::min(1.f,std::max(-1.f,ry)))*backdrop.height);
    const int dx=backdrop.width/80, dy=backdrop.height/60;
    std::array<float,3> rgb{};
    for (int v : {y-dy,y+dy}) for (int u : {x-dx,x+dx}) {
        uint32_t pixel=backdrop.pixels[v*backdrop.stride+u];
        for (unsigned i=0;i<3;++i) rgb[i]+=.25f*((pixel>>(8*i))&255);
    }
    return rgb;
}
using wardrobe_detail::Material;
struct Piece {
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
};
struct Model {
    std::array<Material, 27> materials{};
    unsigned skinMaterials = 0;
    bool hasDiscHead = false, hasSmart = false, hasComics = false, hasSmartHead = false, hasDoom = false, hasRoyal = false;
    std::vector<Piece> pieces;
    std::array<std::vector<Palette>, 2> idle;
    bool load() {
        std::ifstream file("media/costumes/ash-preview.bin", std::ios::binary);
        auto read = [&](void *p, size_t n) { return bool(file.read(static_cast<char *>(p), n)); };
        uint32_t signature;
        if (!read(&signature, 4) || (signature != 0x34564341 && signature != 0x35564341 &&
                                     signature != 0x36564341 && signature != 0x37564341 && signature != 0x38564341 && signature != 0x39564341 && signature != 0x41564341 && signature != 0x42564341 && signature != 0x43564341 && signature != 0x44564341 && signature != 0x45564341 && signature != 0x46564341 && signature != 0x47564341 && signature != 0x48564341 && signature != 0x49564341 && signature != 0x4a564341))
            return false;
        const bool hdFace = signature >= 0x37564341;
        const bool packed = signature >= 0x39564341;
        // Read older playtest packages with extra pieces so both weapon props
        // can still be located at the end of the file.
        const bool revised = signature == 0x47564341;
        hasRoyal = signature == 0x4a564341;
        hasDoom = hasRoyal || signature == 0x49564341;
        hasSmartHead = hasDoom || signature == 0x48564341;
        hasComics = hasSmartHead || revised || signature == 0x46564341;
        hasSmart = hasComics || signature == 0x45564341;
        hasDiscHead = hasSmart || signature == 0x44564341;
        const bool legacyExtra = signature == 0x42564341 || signature == 0x43564341;
        skinMaterials = hasRoyal ? 25 : hasDoom ? 22 : hasSmartHead ? 21 : revised ? 20 : hasComics ? 21 : (hasSmart || legacyExtra) ? 16 : hasDiscHead || signature == 0x41564341 ? 15 : signature >= 0x38564341 ? 14 : hdFace || signature == 0x36564341 ? 13 : signature == 0x35564341 ? 10 : 6;
        pieces.resize(hasRoyal ? 28 : hasDoom ? 24 : hasSmartHead ? 22 : revised ? 21 : hasComics ? 23 : hasSmart ? 17 : hasDiscHead ? 16 : signature == 0x43564341 ? 19 : legacyExtra ? 18 : skinMaterials >= 13 ? skinMaterials : 10);
        for (size_t i = 0; i < skinMaterials + 2; ++i) {
            auto &m = materials[i];
            const bool face = hdFace && i == 11;
            if (!read(&m.size, 4) || !m.size || m.size > (face ? 1024u : 512u) || (m.size & (m.size - 1)))
                return false;
            m.pixels.resize(m.size * m.size);
            if (face || i >= skinMaterials) {
                auto readMip = [&](unsigned side, std::vector<uint32_t> &pixels) {
                    return packed ? readBc1(file, side, pixels) : read(pixels.data(), 4 * pixels.size());
                };
                if (!readMip(m.size, m.pixels)) return false;
                if (face) {
                    if (m.size != 1024) return false;
                    for (unsigned side = m.size / 2; side >= 16; side /= 2) {
                        m.mips.emplace_back(side * side);
                        auto &mip = m.mips.back();
                        if (!readMip(side, mip)) return false;
                    }
                }
            } else {
                std::array<uint32_t, 256> colors;
                std::vector<uint8_t> indices(m.pixels.size());
                if (!read(colors.data(), sizeof(colors)) || !read(indices.data(), indices.size())) return false;
                std::transform(indices.begin(), indices.end(), m.pixels.begin(), [&](uint8_t k) { return colors[k]; });
            }
        }
        for (auto &piece : pieces) {
            uint32_t n, t;
            if (!read(&n, 4) || !read(&t, 4) || !n || n > 16000 || !t || t > 24000)
                return false;
            piece.vertices.resize(n);
            piece.indices.resize(3 * t);
            if (!read(piece.vertices.data(), n * sizeof(Vertex)) || !read(piece.indices.data(), t * 6))
                return false;
            for (const auto &v : piece.vertices)
                for (auto joint : v.joint)
                    if (joint >= 40)
                        return false;
            for (auto i : piece.indices)
                if (i >= n)
                    return false;
        }
        for (auto &clip : idle) {
            uint32_t frames;
            if (!read(&frames, 4) || !frames || frames > 1024)
                return false;
            clip.resize(frames);
            if (!read(clip.data(), frames * sizeof(Palette)))
                return false;
        }
        return true;
    }

    void sample(double seconds, Palette &result) const {
        const size_t standing = idle[0].size(), total = 4 * standing + idle[1].size();
        double now = std::fmod(seconds * 30.0, static_cast<double>(total));
        auto pose = [&](size_t t) -> const Palette & {
            t %= total;
            return t < 4 * standing ? idle[0][t % standing] : idle[1][t - 4 * standing];
        };
        size_t frame = static_cast<size_t>(now);
        const auto &a = pose(frame), &b = pose(frame + 1);
        float fraction = float(now - frame);
        for (size_t j = 0; j < result.size(); ++j)
            for (size_t k = 0; k < 12; ++k)
                result[j][k] = a[j][k] + fraction * (b[j][k] - a[j][k]);
    }
};
void triangle(uint32_t *dst, int stride, int w, int h, float *depth, const Material &m, const Projected &a,
              const Projected &b, const Projected &c, unsigned finish=0, bool depthOnly=false,bool sceneSilver=false) {
    int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    int x1 = std::min(w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    int y1 = std::min(h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    float area = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (std::abs(area) < .001f)
        return;
    float sx = (b.y - c.y) / area, tx = (c.y - a.y) / area;
    unsigned size = m.size;
    const uint32_t *pixels = m.pixels.data();
    const bool filter = !depthOnly && !m.mips.empty();
    if (filter) {
        float sy = (c.x - b.x) / area, ty = (a.x - c.x) / area;
        auto footprint = [&](float ds, float dt) {
            return std::hypot(ds * (a.u - c.u) + dt * (b.u - c.u),
                              ds * (a.v - c.v) + dt * (b.v - c.v)) * m.size;
        };
        float span = std::max(footprint(sx, tx), footprint(sy, ty));
        for (const auto &mip : m.mips) {
            if (span < 2.f) break;
            span *= .5f;
            size /= 2;
            pixels = mip.data();
        }
    }
    // The four-wing museum atlas is 4608 wide. A bit mask would fold
    // the UVs of its exhibits into unrelated tiles in the inspection pane.
    auto wrap = [size](int coord) -> unsigned {
        if (unsigned(coord) < size) return unsigned(coord);
        const int rem = coord % int(size);
        return unsigned(rem < 0 ? rem + int(size) : rem);
    };
    for (int y = y0; y <= y1; ++y) {
        float s = sx * (x0 + .5f - c.x) + (c.x - b.x) * (y + .5f - c.y) / area;
        float t = tx * (x0 + .5f - c.x) + (a.x - c.x) * (y + .5f - c.y) / area;
        for (int x = x0; x <= x1; ++x, s += sx, t += tx) {
            float r = 1 - s - t;
            if (std::min(s, std::min(t, r)) < -.0001f)
                continue;
            float z = s * a.z + t * b.z + r * c.z;
            if (z <= depth[y * w + x])
                continue;
            depth[y * w + x] = z;
            if (depthOnly) continue;
            float fu = (s * a.u + t * b.u + r * c.u) * size - (filter ? .5f : 0.f);
            float fv = (s * a.v + t * b.v + r * c.v) * size - (filter ? .5f : 0.f);
            int iu = static_cast<int>(std::floor(fu)), iv = static_cast<int>(std::floor(fv));
            unsigned u = wrap(iu), v = wrap(iv);
            uint32_t color = pixels[v * size + u];
            float l = s * a.light + t * b.light + r * c.light;
            float gleam=0, silverMix=0;
            if (finish) {
                float red=float((color>>16)&255),green=float((color>>8)&255),blue=float(color&255);
                auto unit=[](float n){return std::min(1.f,std::max(0.f,n));};
                float mask=finish==6 ? unit((red-blue-39)/58)*unit((green-blue-25)/44) : unit((green-30)/87);
                if (finish==7) mask=unit((108-green)/53)*unit((23-std::abs(blue-red))/15);
                if (finish==9) {
                    const float hu=(u+.5f)/size, hv=(v+.5f)/size;
                    const bool metal=(hu<.5f && hv>.5f) || (hu>=.5f && hu<.805f && hv>.82f);
                    mask=metal ? .62f : 0.f;
                }
                if (finish==8) {
                    const float hu=(u+.5f)/size, hv=(v+.5f)/size;
                    const bool scalp=(hu<.17f && hv<.28f) ||
                        (hv>.35f && hv<.84f && (hv<.45f || hu<.23f || hu>.77f));
                    mask=scalp ? unit((104-red)/42)*unit((43-(red-green))/25) : 0.f;
                }
                if (finish==5) mask=unit((green-51)/88);
                float facing=s*a.gloss+t*b.gloss+r*c.gloss;
                if (finish==5) {
                    float band=facing+.12f*((fu+.5f)/size-.5f)+.18f*((fv+.5f)/size-.5f);
                    gleam=mask*(12.f+100.f*std::exp2(-7.f*std::abs(band-.20f))
                                +170.f*std::exp2(-33.f*std::abs(band-.24f)));
                    if (sceneSilver) { silverMix=.68f*mask; gleam*=.53f; }
                } else gleam=mask*facing*(finish==8 ? .39f : finish==7 ? .53f : 1.f);
            }
            auto lit = [&](unsigned shift) {
                float value = float((color >> shift) & 255);
                if (filter) {
                    unsigned right = u + 1 == size ? 0 : u + 1, down = v + 1 == size ? 0 : v + 1;
                    auto channel = [&](unsigned x, unsigned y) { return float((pixels[y * size + x] >> shift) & 255); };
                    float dx = fu - iu, dy = fv - iv;
                    float top = value + dx * (channel(right, v) - value);
                    float bottom = channel(u, down) + dx * (channel(right, down) - channel(u, down));
                    value = top + dy * (bottom - top);
                }
                float tint=finish==6 ? (shift==0 ? .48f : shift==8 ? .85f : 1.f) : 1.f;
                value*=l;
                if (silverMix>0) {
                    unsigned channel=shift/8;
                    const float reflected=s*a.reflection[channel]+t*b.reflection[channel]+r*c.reflection[channel];
                    value+=(reflected-value)*silverMix;
                }
                return uint32_t(std::min(255.f, value + gleam*tint)) << shift;
            };
            dst[y * stride + x] = lit(16) | lit(8) | lit(0);
        }
    }
}
} // namespace

bool draw_costume_preview(uint32_t *panel, int stride, int x, int y, int w, int h, AshCostume costume,
                          double seconds, bool silhouette,const PreviewBackdrop &backdrop) {
    static Model model;
    static const bool loaded = model.load();
    const bool medieval = costume == ASH_MEDIEVAL;
    if (costume == ASH_ROYAL && !model.hasRoyal) return false;
    if (costume == ASH_DOOM && !model.hasDoom) return false;
    if (costume >= ASH_THE_KING && !model.hasComics) return false;
    if (!loaded || unsigned(costume) >= ASH_COSTUME_COUNT || (costume == ASH_S_MART && !model.hasSmart) || (costume == ASH_ELM_STREET && model.skinMaterials < 15) || (costume == ASH_CRYSTAL_LAKE && model.skinMaterials < 14) || (costume == ASH_DEADITE && model.skinMaterials < 10) || (costume == ASH_ASHLEY_K && model.skinMaterials < 13) || w < 4 || h < 4)
        return false;
    static std::vector<float> depth;
    static std::vector<Projected> projected;
    depth.assign(size_t(w) * h, -std::numeric_limits<float>::infinity());
    double angle = seconds*.36-.19;
    float cs = float(std::cos(angle)), sn = float(std::sin(angle));
    float scale = std::min(h / 14.30f, w / 9.8f);
    Palette pose;
    model.sample(seconds, pose);
    static ash_forelock::Spring curl;
    std::array<ash_forelock::Vec,ash_forelock::rings> curlOffsets{};
    const bool smartHead = costume == ASH_S_MART && model.hasSmartHead;
    if (smartHead) {
        const float world[16] = {cs,0,-sn,0, 0,1,0,0, sn,0,cs,0, 0,0,0,1};
        curl.update(ash_forelock::pose(world,pose[5].data(),pose[11].data(),pose[30].data()),seconds,false);
        for (unsigned ring=1; ring<curlOffsets.size(); ++ring) curlOffsets[ring]=curl.offset(ring);
    } else {
        curl.time = -1.;
    }
    constexpr unsigned textures[] = {0, 1, 2, 3, 4, 0, 1, 5};
    const bool enhanced = recomp_enhanced_art()!=0;
    const uint32_t groups = ash_costume_groups(costume, model.hasRoyal ? 32 : model.hasDoom ? 28 : model.hasSmartHead ? 26 : model.skinMaterials == 20 ? 25 : model.hasComics ? 27 : model.hasSmart ? 21 : model.hasDiscHead ? 20 : 19, enhanced);
    for (unsigned g = 0; g < model.pieces.size(); ++g) {
        const unsigned props = unsigned(model.pieces.size()) - 2;
        unsigned texture;
        if (g >= props) {
            if (costume == ASH_ROYAL) continue; // Both gilded props are part of the skin.
            if (g == props + 1 && (medieval || costume == ASH_DOOM || (model.hasComics && comic_prosthetic(costume)))) continue;
            texture = model.skinMaterials + g - props;
        } else {
            const bool deadite = costume == ASH_DEADITE && g < 4;
            const unsigned group = deadite ? 10+g : g < 8 ? g : g+6;
            if ((!model.hasDiscHead && g >= 13) || !(groups & (1u << group))) continue;
            constexpr unsigned wardrobeTextures[] = {10,11,12,13,14,2,15,16,17,18,19,20,20};
            texture = group >= 28 ? (group < 30 ? 22 : group-7) : model.hasDoom && group >= 26 ? 21 : deadite ? 6+g : g < 8 ? textures[g] : wardrobeTextures[g-8];
        }
        const auto &piece = model.pieces[g];
        unsigned finish=!silhouette && model.hasComics && g<props && recomp_debug_reflections() ?
                        (texture==17 || texture>=22 ? 6u : texture==(model.hasSmartHead ? 19u : model.skinMaterials-1) ? 5u :
                         texture==16 ? 7u : model.hasDoom && texture==21 ? 9u : model.hasSmartHead && texture==20 ? 8u : 0u) : 0u;
        const Material *detail=!silhouette && enhanced && (model.hasSmartHead || model.skinMaterials==20) && g<props
                             ? wardrobe_detail::bank().get(texture) : nullptr;
        const auto &surface=detail ? *detail : model.materials[texture];
        projected.resize(piece.vertices.size());
        for (size_t i = 0; i < projected.size(); ++i) {
            const auto &v = piece.vertices[i];
            float p[3]{}, n[3]{};
            ash_forelock::Vec bind{v.x,v.y,v.z};
            if (smartHead && texture==20 && v.padding[0]==0xFC && v.padding[1]<curlOffsets.size())
                bind = bind+curlOffsets[v.padding[1]];
            for (int k = 0; k < 3 && v.weight[k]; ++k) {
                const auto &m = pose[v.joint[k]];
                float weight = v.weight[k] / 255.f;
                for (int axis = 0; axis < 3; ++axis) {
                    const float *r = m.data() + 4 * axis;
                    p[axis] += weight * (r[0] * bind.x + r[1] * bind.y + r[2] * bind.z + r[3]);
                    n[axis] += weight * (r[0] * v.nx + r[1] * v.ny + r[2] * v.nz);
                }
            }
            float z = cs * p[2] - sn * p[0], nx = cs * n[0] + sn * n[2], nz = cs * n[2] - sn * n[0];
            float light = .70f + .48f * std::max(0.f, -.44f * nx + .62f * n[1] + .64f * nz) +
                          .11f * std::max(0.f, .6f * nx - .8f * nz);
            if (g >= props) light = .48f + .65f * v.nx; // Retail prop vertex lighting.
            projected[i] = {w * .5f + (cs * p[0] + sn * p[2]) * scale,
                            h * .95f - (p[1] - .075f * z) * scale,
                            z,
                            light,
                            v.u,
                            v.v, finish==5 ? .46f*(2*nz*nx)+.79f*(2*nz*n[1])+.40f*(2*nz*nz-1) :
                                  finish ? 14.f+110.f*std::pow(std::min(1.f,std::abs(-.37f*nx+.43f*n[1]+.824f*nz)),12.f) : 0.f};
            if (finish==5 && backdrop.pixels) {
                const float inv=2.f*nz/std::max(.0001f,nx*nx+n[1]*n[1]+nz*nz);
                projected[i].reflection=reflectedBackdrop(backdrop,inv*nx,inv*n[1]);
            }
        }
        for (size_t i = 0; i < piece.indices.size(); i += 3)
            triangle(panel + size_t(y) * stride + x, stride, w, h, depth.data(), surface,
                     projected[piece.indices[i]], projected[piece.indices[i + 1]],
                     projected[piece.indices[i + 2]],finish,silhouette,finish==5 && backdrop.pixels);
    }
    if (silhouette) {
        // The same skinned mesh supplies the contour, including the outfit-specific props.
        const int edge=std::max(1,std::min(4,(h+180)/360));
        auto covered=[&](int u,int v) {
            return u>=0 && u<w && v>=0 && v<h && std::isfinite(depth[size_t(v)*w+u]);
        };
        for (int v=0;v<h;++v) {
            const float dy=(v-h*.51f)/(h*.54f);
            auto *dst=panel+size_t(y+v)*stride+x;
            for (int u=0;u<w;++u) {
                if (covered(u,v)) {
                    const unsigned neighbors=covered(u-edge,v)+covered(u+edge,v)+covered(u,v-edge)+covered(u,v+edge);
                    constexpr uint32_t ink[]={0x9da18b,0x89957e,0x6c7e68,0x4c5d4b,0x090e0c};
                    dst[u]=ink[neighbors];
                } else {
                    // A pool of light in the fog keeps a dark silhouette legible as it rotates.
                    const float dx=(u-w*.50f)/(w*.48f);
                    const float pool=std::max(0.f,1.f-dx*dx-dy*dy);
                    const unsigned light=unsigned(33.f*pool*pool);
                    const uint32_t c=dst[u];
                    dst[u]=(std::min(255u,((c>>16)&255)+light)<<16)|
                           (std::min(255u,((c>>8)&255)+light*6/5)<<8)|std::min(255u,(c&255)+light*4/5);
                }
            }
        }
    }
    return true;
}

// The inspection pane is rendered in software. Sample the same quadratic
// blade as the world shader, in the pane's own orbit and depth coordinates.
static void inspectLightning(const Projected &a,const Projected &m,const Projected &b,float scale,
                             uint32_t *pixels,int stride,int w,int h,const float *depth) {
    const auto tick=lightning::millis()/66;
    uint32_t seed=uint32_t(tick);
    const float width=std::max(.75f,scale*.033f);
    for (int fork=0;fork<2;++fork) {
        Projected last=a;
        for (int i=1;i<=28;++i) {
            const float t=i/28.f;
            auto arc=[&](float x,float y,float z) {
                return x*(1-t)*(1-2*t)+4*t*(1-t)*y+z*t*(2*t-1);
            };
            Projected p{arc(a.x,m.x,b.x),arc(a.y,m.y,b.y),arc(a.z,m.z,b.z)};
            seed=1664525u*seed+1013904223u;
            float jitter=float(seed>>16)/65535.f-.5f;
            p.y+=scale*std::min(1.f,12*t*(1-t))*(.31f*jitter+(fork ? .15f : -.09f));
            const float dx=p.x-last.x,dy=p.y-last.y;
            const float inv=1/std::max(.001f,dx*dx+dy*dy);
            const int x0=std::max(0,int(std::min(p.x,last.x)-4*width));
            const int y0=std::max(0,int(std::min(p.y,last.y)-4*width));
            const int x1=std::min(w,int(std::max(p.x,last.x)+4*width+1));
            const int y1=std::min(h,int(std::max(p.y,last.y)+4*width+1));
            for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) {
                float u=x+.5f-last.x,v=y+.5f-last.y;
                const float s=std::max(0.f,std::min(1.f,(u*dx+v*dy)*inv));
                if (last.z+s*(p.z-last.z)+.16f<depth[y*w+x]) continue;
                u-=s*dx;v-=s*dy;
                const float d=(u*u+v*v)/(width*width);
                const float core=std::exp(-d)*(fork ? .68f : 1.f),glow=std::exp(-.19f*d);
                auto &dst=pixels[y*stride+x];
                auto add=[&](unsigned shift,float value) {
                    return std::min(255u,((dst>>shift)&255)+unsigned(value))<<shift;
                };
                dst=add(16,176*core+10*glow)|add(8,215*core+48*glow)|add(0,255*core+110*glow);
            }
            last=p;
        }
    }
}

void raster_museum_object(const MuseumMesh &mesh,const MuseumExhibit &station,const std::vector<uint8_t> &packed,
                          unsigned side,unsigned levels,uint32_t *pixels,int stride,int w,int h,float yaw,float pitch,
                          const PreviewBackdrop *backdrop) {
    static const uint8_t *lastAtlas=nullptr;
    static Material atlas;
    if (lastAtlas!=packed.data()) {
        atlas=Material{};
        atlas.size=side;
        std::istringstream in(std::string(reinterpret_cast<const char*>(packed.data()),packed.size()),std::ios::in|std::ios::binary);
        for(unsigned i=0;i<levels;++i) {
            if (i) atlas.mips.emplace_back();
            auto &dst=i==0 ? atlas.pixels : atlas.mips.back();
            const unsigned size=side>>i;dst.resize(size_t(size)*size);
            if (!readBc1(in,size,dst)) { atlas=Material{}; return; }
        }
        lastAtlas=packed.data();
    }
    if (!atlas.size || w<4 || h<4) return;
    static std::vector<float> depth;
    static std::vector<Projected> projected;
    projected.resize(mesh.vertices.size());depth.assign(size_t(w)*h,-std::numeric_limits<float>::infinity());
    const float cx=(mesh.low[0]+mesh.high[0])*.5f,cy=(mesh.low[1]+mesh.high[1])*.5f,cz=(mesh.low[2]+mesh.high[2])*.5f;
    // A fixed model-space pivot and scale keep the object steady as its silhouette turns.
    const float cs=std::cos(yaw),sn=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    float scale=std::min(w*.85f,h*.86f)/std::max(2*mesh.radius,.1f);
    if (station.creature) {
        // Long tails should fill the wide pane without shrinking a front view.
        // Bound every horizontal rotation at this tilt so the zoom stays steady
        // while turning and the wings, head and tail always stay in frame.
        float vertical=.05f;
        for (const auto &v:mesh.vertices) {
            const float reach=std::hypot(v.x-cx,v.z-cz);
            vertical=std::max(vertical,std::abs((v.y-cy)*cp)+reach*std::abs(sp));
        }
        scale=std::min(.45f*w/std::max(.05f,mesh.radius),.45f*h/vertical);
    }
    auto project=[&](float x,float y,float z) {
        const float dx=x-cx,dy=y-cy,dz=z-cz;
        float u=dz*station.nx-dx*station.nz, f=dx*station.nx+dz*station.nz;
        float right=u*cs+f*sn,front=f*cs-u*sn;
        return Projected{w*.5f+right*scale,h*.5f-(dy*cp-front*sp)*scale,front*cp+dy*sp};
    };
    for (size_t i=0;i<projected.size();++i) {
        const auto &v=mesh.vertices[i];
        auto &p=projected[i];
        p=project(v.x,v.y,v.z);
        p.light=.20f+.90f*float(v.color&255)/255.f;
        p.u=v.u;p.v=v.v;
    }
    const bool reflections=recomp_debug_reflections()!=0;
    for (size_t i=0;i<mesh.indices.size();i+=3) {
        const auto ia=mesh.indices[i], ib=mesh.indices[i+1], ic=mesh.indices[i+2];
        auto a=projected[ia], b=projected[ib], c=projected[ic];
        unsigned tag=mesh.vertices[ia].color>>24;
        unsigned finish=reflections ? (tag==254 ? 6u : tag==253 ? 5u : tag==252 ? 7u : 0u) : 0u;
        if (finish) {
            float bx=b.x-a.x, by=a.y-b.y, bz=(b.z-a.z)*scale;
            float cx=c.x-a.x, cy=a.y-c.y, cz=(c.z-a.z)*scale;
            float nx=by*cz-bz*cy,ny=bz*cx-bx*cz,nz=bx*cy-by*cx;
            float n=std::sqrt(nx*nx+ny*ny+nz*nz);
            float halfAngle=std::abs(-.37f*nx+.43f*ny+.824f*nz)/std::max(n,.0001f);
            float inv=1.f/std::max(n,.0001f);
            float facing=2*nz*inv*inv*(.46f*nx+.79f*ny+.40f*nz)-.40f;
            a.gloss=b.gloss=c.gloss=finish==5 ? facing : 14.f+110.f*std::pow(std::min(1.f,halfAngle),12.f);
            if (finish==5 && backdrop)
                a.reflection=b.reflection=c.reflection=reflectedBackdrop(*backdrop,2*nz*nx*inv*inv,2*nz*ny*inv*inv);
        }
        triangle(pixels,stride,w,h,depth.data(),atlas,a,b,c,finish,false,finish==5 && backdrop);
    }
    if (station.title==L"Electric Sword") {
        auto at=[&](const lightning::Point &v) { return project(v[0],v[1],v[2]); };
        const auto blade=museum_sword_blade(station);
        inspectLightning(at(blade.guard),at(blade.middle),at(blade.tip),scale,pixels,stride,w,h,depth.data());
    }
}

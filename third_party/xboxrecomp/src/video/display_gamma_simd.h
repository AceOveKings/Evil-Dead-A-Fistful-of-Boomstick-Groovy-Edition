/* Exact byte-table scanout correction for x64 MSVC. The baseline executable
 * selects these routines only when both the processor and OS support them. */
#pragma once
#if defined(_M_X64) && defined(_MSC_VER) && _MSC_VER >= 1920 && !defined(__clang__)
#define FB_HAS_SIMD_GAMMA 1
#include <immintrin.h>
#include <intrin.h>

enum GammaPath { GAMMA_SCALAR, GAMMA_AVX2, GAMMA_VBMI };

static enum GammaPath gamma_path(void)
{
    int cpu[4];
    __cpuid(cpu, 0);
    if (cpu[0] < 7) return GAMMA_SCALAR;
    __cpuid(cpu, 1);
    if ((cpu[2] & 0x18000000) != 0x18000000) return GAMMA_SCALAR;
    unsigned long long state = _xgetbv(0);
    if ((state & 6) != 6) return GAMMA_SCALAR;
    __cpuidex(cpu, 7, 0);
    if ((state & 0xe6) == 0xe6 && (cpu[1] & (1u << 16)) &&
        (cpu[1] & (1u << 30)) && (cpu[2] & 2)) return GAMMA_VBMI;
    return (cpu[1] & (1u << 5)) ? GAMMA_AVX2 : GAMMA_SCALAR;
}

/* Each byte selects one of 16 curves of 16 entries. The low nibble
 * indexes within a curve. The four high bits select between curves. */
static __forceinline __m256i gamma_lookup32(const __m256i *curves, __m256i index, __m256i bit4)
{
    return _mm256_blendv_epi8(_mm256_shuffle_epi8(curves[0], index),
                              _mm256_shuffle_epi8(curves[1], index), bit4);
}
static __forceinline __m256i gamma_lookup64(const __m256i *curves, __m256i index,
                                            __m256i bit4, __m256i bit5)
{
    return _mm256_blendv_epi8(gamma_lookup32(curves, index, bit4),
                              gamma_lookup32(curves + 2, index, bit4), bit5);
}
static __forceinline __m256i gamma_lookup128(const __m256i *curves, __m256i index,
                                             __m256i bit4, __m256i bit5, __m256i bit6)
{
    return _mm256_blendv_epi8(gamma_lookup64(curves, index, bit4, bit5),
                              gamma_lookup64(curves + 4, index, bit4, bit5), bit6);
}
static __declspec(noinline) void gamma_avx2(uint32_t *pixels, uint32_t count, const uint8_t *table)
{
    __m256i curves[16];
    for (unsigned i = 0; i < 16; ++i)
        curves[i] = _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i *)(table + 16*i)));
    for (unsigned i = 0; i < count; i += 8) {
        __m256i c = _mm256_loadu_si256((const __m256i *)(pixels + i));
        __m256i index = _mm256_and_si256(c, _mm256_set1_epi8(15));
        __m256i bit4 = _mm256_slli_epi16(c, 3), bit5 = _mm256_slli_epi16(c, 2), bit6 = _mm256_slli_epi16(c, 1);
        __m256i low = gamma_lookup128(curves, index, bit4, bit5, bit6);
        __m256i high = gamma_lookup128(curves + 8, index, bit4, bit5, bit6);
        __m256i rgb = _mm256_blendv_epi8(low, high, c);
        _mm256_storeu_si256((__m256i *)(pixels + i), _mm256_blendv_epi8(rgb, c, _mm256_set1_epi32(0xff000000)));
    }
}

static __declspec(noinline) void gamma_vbmi(uint32_t *pixels, uint32_t count, const uint8_t *table)
{
    __m512i t0 = _mm512_loadu_si512(table), t1 = _mm512_loadu_si512(table + 64);
    __m512i t2 = _mm512_loadu_si512(table + 128), t3 = _mm512_loadu_si512(table + 192);
    for (unsigned i = 0; i < count; i += 16) {
        __m512i c = _mm512_loadu_si512(pixels + i);
        __m512i low = _mm512_permutex2var_epi8(t0, c, t1), high = _mm512_permutex2var_epi8(t2, c, t3);
        __m512i rgb = _mm512_mask_blend_epi8(_mm512_movepi8_mask(c), low, high);
        _mm512_storeu_si512(pixels + i, _mm512_mask_mov_epi8(rgb, 0x8888888888888888ull, c));
    }
}
#endif


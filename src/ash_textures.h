#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ash_textures {
// Fingerprint the swizzled index data and palette together. Guest addresses
// change on level loads and are subsequently reused for unrelated materials.
inline const char *identify(const uint8_t *indices, const uint8_t *palette) {
    uint64_t hash = 14695981039346656037ull;
    for (unsigned i = 0; i < 128 * 128; ++i) hash = (hash ^ indices[i]) * 1099511628211ull;
    for (unsigned i = 0; i < 1024; ++i) hash = (hash ^ palette[i]) * 1099511628211ull;
    switch (hash) {
    case 0x959c772ebdf10affull: return "boots";
    case 0x5ea72d398f97aa2bull: return "arms";
    case 0x8039c293015d0f29ull: return "face";
    case 0x4d6c498d088fc5e7ull: return "shirt";
    default: return nullptr;
    }
}

// Two quarter-pixel phases of a Catmull–Rom filter. Clamp each result to
// the neighboring texels so bright highlights cannot ring into dark seams.
inline std::vector<uint32_t> magnify(const uint32_t *source) {
    constexpr int kernel[2][4] = {{-3,29,111,-9}, {-9,111,29,-3}};
    auto clamp = [](int v,int lo,int hi) { return std::min(hi,std::max(lo,v)); };
    std::vector<uint32_t> output(256 * 256);
    for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
        int left = (x+1)/2-1, top = (y+1)/2-1;
        int sum[3]{}, low[3]{255,255,255}, high[3]{};
        for (int dy = 0; dy < 4; ++dy) for (int dx = 0; dx < 4; ++dx) {
            int sx = clamp(left+dx-1,0,127), sy = clamp(top+dy-1,0,127);
            uint32_t sample = source[sy*128+sx];
            int weight = kernel[x&1][dx] * kernel[y&1][dy];
            for (int c = 0; c < 3; ++c) {
                int value = (sample >> (8*c)) & 255;
                sum[c] += value * weight;
                if (dx >= 1 && dx <= 2 && dy >= 1 && dy <= 2) {
                    low[c] = std::min(low[c],value);
                    high[c] = std::max(high[c],value);
                }
            }
        }
        uint32_t pixel = 0xff000000u; // All four identified palettes are opaque.
        for (int c = 0; c < 3; ++c)
            pixel |= uint32_t(clamp((sum[c]+8192)/16384,low[c],high[c])) << (8*c);
        output[y*256+x] = pixel;
    }
    return output;
}
}

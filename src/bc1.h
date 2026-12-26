#pragma once
#include <cstdint>
#include <istream>
#include <vector>

// Decode the native BC1 blocks for the CPU previews and the Museum entrance.
inline bool readBc1(std::istream &file,unsigned side,std::vector<uint32_t> &pixels,unsigned height=0) {
    if (!height) height=side;
    if (side < 4 || side % 4 || height % 4 || pixels.size() != size_t(side) * height) return false;
    struct Block { uint16_t a, b; uint32_t indices; };
    static_assert(sizeof(Block) == 8);
    std::vector<Block> strip(side / 4);
    for (unsigned y = 0; y < height; y += 4) {
        if (!file.read(reinterpret_cast<char *>(strip.data()), strip.size() * sizeof(Block))) return false;
        for (unsigned bx = 0; bx < strip.size(); ++bx) {
            const Block &block = strip[bx];
            uint32_t colors[4] = {0xff000000u, 0xff000000u, 0xff000000u,
                                  block.a > block.b ? 0xff000000u : 0u};
            for (unsigned ch = 0; ch < 3; ++ch) {
                unsigned shift = ch == 2 ? 11 : ch * 5, mask = ch == 1 ? 63 : 31;
                unsigned a = ((block.a >> shift) & mask) * 255 / mask;
                unsigned b = ((block.b >> shift) & mask) * 255 / mask;
                colors[0] |= a << (8 * ch);
                colors[1] |= b << (8 * ch);
                colors[2] |= (block.a > block.b ? (2*a+b)/3 : (a+b)/2) << (8*ch);
                if (block.a > block.b) colors[3] |= ((a+2*b)/3) << (8*ch);
            }
            uint32_t bits = block.indices;
            for (unsigned dy = 0; dy < 4; ++dy)
                for (unsigned dx = 0; dx < 4; ++dx, bits >>= 2)
                    pixels[(y+dy)*side + bx*4+dx] = colors[bits & 3];
        }
    }
    return true;
}

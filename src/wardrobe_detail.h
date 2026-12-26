#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>

namespace wardrobe_detail {
struct Material {
    unsigned size{};
    std::vector<uint32_t> pixels;
    std::vector<std::vector<uint32_t>> mips;
};

// The guest data is still the disc-sized paletted artwork. Only substitute
// a host texture after its dimensions, index samples and palette all match.
struct Record {
    uint32_t slot, native, first, last, palette, size, offset;
};
static_assert(sizeof(Record)==28);
class Bank {
    static constexpr size_t slots=22;
    std::array<Record,slots> records{};
    std::array<Material,slots> materials{};
    std::array<std::once_flag,slots> loaded{};
    static const char *path() { return "media/costumes/wardrobe-detail.bin"; }
public:
    Bank() {
        std::ifstream file(path(),std::ios::binary|std::ios::ate);
        if (!file) return;
        const auto length=file.tellg();
        file.seekg(0);
        uint32_t header[2]{};
        if (!file.read(reinterpret_cast<char*>(header),sizeof header) ||
            std::memcmp(header,"WDT1",4) || header[1]>slots) return;
        std::array<Record,slots> table{};
        for (unsigned i=0;i<header[1];++i) {
            Record r{};
            if (!file.read(reinterpret_cast<char*>(&r),sizeof r) || r.slot>=slots ||
                table[r.slot].size || r.native<64 || r.native>1024 || (r.native&(r.native-1)) ||
                r.size<r.native || r.size>1024 || (r.size&(r.size-1)) ||
                r.offset<8+header[1]*sizeof r || uint64_t(r.offset)+4ull*r.size*r.size>uint64_t(length)) return;
            table[r.slot]=r;
        }
        records=table;
    }
    const Record *match(unsigned side,const uint8_t *raw,unsigned bytes,const uint8_t *pal) const {
        if (!pal || bytes!=side*side || bytes<4) return nullptr;
        uint32_t first,last;
        std::memcpy(&first,raw,4);
        std::memcpy(&last,raw+bytes-4,4);
        for (const auto &r:records) {
            if (r.native!=side || r.first!=first || r.last!=last) continue;
            uint32_t hash=2166136261u;
            for (unsigned j=0;j<1024;++j) hash=(hash^pal[j])*16777619u;
            if (hash==r.palette) return &r;
        }
        return nullptr;
    }
    const Material *get(unsigned slot) {
        if (slot>=slots || !records[slot].size) return nullptr;
        std::call_once(loaded[slot],[&,slot]{
            const auto &r=records[slot];
            std::ifstream file(path(),std::ios::binary);
            Material m;
            m.size=r.size;
            m.pixels.resize(size_t(r.size)*r.size);
            file.seekg(r.offset);
            if (!file.read(reinterpret_cast<char*>(m.pixels.data()),m.pixels.size()*4)) return;
            const uint32_t *src=m.pixels.data();
            for (unsigned w=m.size/2;w;w/=2) {
                m.mips.emplace_back(size_t(w)*w);
                auto &out=m.mips.back();
                for (unsigned y=0;y<w;++y) for (unsigned x=0;x<w;++x) {
                    const uint32_t *p=src+4*y*w+2*x;
                    const uint32_t a=p[0], b=p[1], c=p[2*w], d=p[2*w+1];
                    const uint32_t rb=(((a&0xff00ff)+(b&0xff00ff)+(c&0xff00ff)+(d&0xff00ff)+0x20002)>>2)&0xff00ff;
                    const uint32_t g=(((a&0xff00)+(b&0xff00)+(c&0xff00)+(d&0xff00)+0x200)>>2)&0xff00;
                    out[y*w+x]=0xff000000|rb|g;
                }
                src=out.data();
            }
            materials[slot]=std::move(m);
        });
        return materials[slot].size ? &materials[slot] : nullptr;
    }
};
inline Bank &bank() { static Bank instance; return instance; }
}


#include "ash_voice.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
struct JawVertex { unsigned index; float y, z, weight; };
struct Head {
    unsigned count{};
    std::vector<JawVertex> jaw;
};
// Use the bind pose from the same wardrobe that the title loads. Always deform
// from these coordinates so stopping a line or reloading a level restores rest.
Head readHead(unsigned group) {
    Head head;
    std::ifstream file("game/ANM/AKT.XBD",std::ios::binary);
    std::array<uint32_t,10> header{};
    if (!file.read(reinterpret_cast<char *>(header.data()),sizeof header) ||
        header[0]!=0x31464d58u) return {};
    const size_t object = 40 + header[5];
    auto field = [&](size_t offset) {
        uint32_t value = 0;
        file.seekg(offset); file.read(reinterpret_cast<char *>(&value),4);
        return value;
    };
    if (group >= (field(object+8)&65535)) return {};
    const size_t record = object+field(object+4)+group*76;
    head.count = field(record+4);
    const size_t first = field(record+68);
    if (!head.count || head.count>65535 || first+head.count>header[9]/44) return {};
    file.seekg(object+header[6]+header[7]+header[8]+4+44*first);
    for (unsigned i=0; i<head.count; ++i) {
        std::array<float,11> vertex;
        if (!file.read(reinterpret_cast<char *>(vertex.data()),44)) return {};
        float x=vertex[0], y=vertex[1], z=vertex[2];
        const bool ashley = group==16;
        const float seam = (ashley ? 10.013f : 10.090f) - .04f*std::abs(x);
        // Anchor the corners, neck and nose. The lip seam opens faster than
        // the chin moves, keeping the lower lip distinct at a distance.
        auto unit=[](float v){return std::min(1.f,std::max(0.f,v));};
        const float chin = ashley ? unit((y-9.50f)/.26f) : unit((y-9.76f)/.15f);
        float w=unit((seam-y)/.043f)*chin*
                unit((.48f-std::abs(x))/.25f)*unit((z-.19f)/.30f);
        if (w>0.f) head.jaw.push_back({i,y,z,w});
    }
    return head;
}
const Head &headForGroup(int group) {
    switch (group) {
    case 16: { static const Head head=readHead(16); return head; }
    case 19: { static const Head head=readHead(19); return head; }
    case 25: { static const Head head=readHead(25); return head; }
    default: { static const Head head=readHead(2); return head; }
    }
}
}
extern "C" void recomp_animate_ash_mouth(void *vertices,unsigned count,int group,int paused) {
    const Head &head=headForGroup(group);
    if (count!=head.count) return;
    const float level=paused ? 0.f : recomp_ash_speech_level();
    auto *bytes=static_cast<unsigned char *>(vertices);
    for (const auto &v:head.jaw) {
        const float displacement=v.weight*level;
        float yz[]={v.y-.144f*displacement,v.z-.044f*displacement};
        std::memcpy(bytes+44*v.index+4,yz,sizeof yz);
    }
    static const bool trace=std::getenv("RECOMP_TRACE_ASH_VOICE")!=nullptr;
    static unsigned reports=0;
    static bool speaking=false;
    if (trace && (level>.13f)!=speaking && reports<160) {
        speaking=level>.13f; ++reports;
        std::fprintf(stderr,"[ASH-MOUTH] level %.3f, %zu driven vertices\n",level,head.jaw.size());
    }
}

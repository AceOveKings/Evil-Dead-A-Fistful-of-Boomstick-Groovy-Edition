#include "cast_effects.h"
#include <vector>
#include <cstdio>

int main() {
    // Dim from the very first visual frame without lowering the opening line.
    static_assert(miscast::selectionLight(0)<256);
    static_assert(miscast::selectionLight(16)<miscast::selectionLight(0));
    static_assert(miscast::selectionLight(400)<miscast::selectionLight(16));
    static_assert(miscast::selectionLight(800)==160);
    static_assert(miscast::selectionLight(8000)==160);
    static_assert(miscast::sceneGain(800,false)==256);
    // A fast handoff must finish the line. A late one must never leave a
    // black screen while loading or add a second fade when it becomes ready.
    constexpr auto end=miscast::durationMs;
    static_assert(miscast::sceneGain(end-miscast::fadeMs,true)==160);
    static_assert(miscast::sceneGain(end-1,true)>0);
    static_assert(miscast::sceneGain(end,true)==0);
    static_assert(miscast::sceneGain(end,false)==160);
    static_assert(miscast::sceneGain(end+3000,false)==160);
    static_assert(miscast::sceneGain(end+3000,true)==0);
    // Edge-crossing forks at an odd resolution, 4:3, 16:9 and ultrawide.
    for (int width : {241,320,427,560}) {
        constexpr int height=240, guard=1024;
        constexpr uint32_t border=0x61776655, fog=0xff051703;
        std::vector<uint32_t> image(width*height+guard*2,border);
        auto first=image.data()+guard, last=first+width*height;
        for (unsigned ms=0;ms<7000;ms+=33) {
            std::fill(first,last,fog);
            miscast::draw(first,width,height,ms);
            for (int i=0;i<guard;++i)
                if (image[i]!=border || last[i]!=border) return 1;
            if (ms==0 && std::all_of(first,last,[fog](uint32_t v){return v==fog;})) return 2;
            if (ms>=end && !std::all_of(first,last,[fog](uint32_t v){return v==fog;})) return 3;
        }
    }
    // Shake must not leave a black bar at the edge or smear successive rows.
    for (int dx : {-3,3}) for (int dy : {-2,2}) {
        uint32_t px[64*64];
        for (unsigned i=0;i<64*64;++i) px[i]=i+1;
        miscast::shake(px,64,64,dx,dy);
        if (px[32*64+32]!=unsigned((32-dy)*64+32-dx+1)) return 4;
        for (auto c:px) if (!c) return 5;
    }
    std::puts("Cast Regeneration effects passed");
}

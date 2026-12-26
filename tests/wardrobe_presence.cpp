#include "wardrobe_presence.h"
#include <cstdio>
#include <cmath>

#define CHECK(ok) do { if (!(ok)) { std::fprintf(stderr,"Wardrobe check failed on line %d\n",__LINE__); return 1; } } while (0)

int main() {
    using namespace wardrobe;
    const auto *downtown=entrance("MAPS\\BINXMF\\EDMAP2.BIN");
    CHECK(downtown && downtown==entrance("maps\\binxmf\\edmap2.bin"));
    CHECK((*downtown)[0]==796.78f && (*downtown)[2]==1407.79f);
    CHECK(!entrance("MAPS\\ARCBIN\\ARCMAP2.BIN") && !entrance("MAPS\\BINXMF\\EDMAP2.BIN.bak"));
    CHECK(!entrance("MAPS\\BINXMF\\EDMAP7.BIN") && !entrance(""));
    for (int rate : {30,60,120,240}) {
        Presence p;
        const float dt=1.f/rate;
        auto step=[&](float d) {p.advance(d*d,0.f,dt);};
        for (int i=0;i<rate;++i) step(500.f); // Resume away from the entrance
        CHECK(p.openness()==0);
        for (int i=0;i<rate;++i) {
            const float before=p.openness();
            step(179.f);
            CHECK(p.openness()>=before && p.openness()-before<.08f);
        }
        CHECK(p.openness()==1);
        for (int i=0;i<rate;++i) step(i%2 ? 181.f : 179.f);
        CHECK(p.openness()==1);
        for (int i=0;i<rate/4;++i) step(193.f);
        float midway=p.openness();
        CHECK(midway>0 && midway<1);
        step(179.f);
        CHECK(p.openness()>midway && p.openness()<1);
        for (int i=0;i<rate;++i) step(195.f);
        CHECK(p.openness()==0);
        for (int i=0;i<rate;++i) p.advance(0.f,85.f,dt);
        CHECK(p.openness()==0);
        for (int i=0;i<rate;++i) step(10.f);
        CHECK(p.openness()==1);
    }
}

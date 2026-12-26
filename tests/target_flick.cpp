#include "player_controls.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(t) do { if (!(t)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#t); std::exit(1); } } while(0)

int main() {
    CHECK(!recomp_aim_flick(1,0,0));
    CHECK(!recomp_aim_flick(1,0,1)); // held while acquiring aim
    CHECK(!recomp_aim_flick(.05f,.02f,1));
    CHECK(!recomp_aim_flick(.32f,0,1));
    CHECK(recomp_aim_flick(.86f,-.25f,1)==AIM_RIGHT);
    for (int i=0;i<240;++i) CHECK(!recomp_aim_flick(.92f,0.f,1));
    CHECK(!recomp_aim_flick(.25f,0,1));
    CHECK(!recomp_aim_flick(.81f,0,1));
    CHECK(!recomp_aim_flick(0,0,1));
    CHECK(recomp_aim_flick(-1,0,1)==AIM_LEFT);
    CHECK(!recomp_aim_flick(0,0,1));
    CHECK(recomp_aim_flick(0,1,1)==AIM_FAR);
    CHECK(!recomp_aim_flick(0,0,1));
    CHECK(recomp_aim_flick(0,-1,1)==AIM_NEAR);

    const AimTarget lock{1,0,30};
    const AimTarget group[]={lock,{2,-9,30},{3,10,30},{4,4,30},{5,-2,-5},{6,0,20},{7,0,51}};
    auto pick=[&](unsigned d,unsigned count=7) { return recomp_aim_neighbor(d,0,0,0,10,lock,group,count); };
    CHECK(pick(AIM_LEFT)==2 && pick(AIM_RIGHT)==4);
    CHECK(pick(AIM_FAR)==7 && pick(AIM_NEAR)==6);
    CHECK(!pick(AIM_RIGHT,2) && !pick(AIM_LEFT,1) && !pick(AIM_LEFT,0));
    const AimTarget rotated[]={{2,31,5},{3,31,-5}};
    CHECK(recomp_aim_neighbor(AIM_RIGHT,1,0,2,0,{1,31,0},rotated,2)==3);
    CHECK(recomp_aim_neighbor(AIM_LEFT,1,0,2,0,{1,31,0},rotated,2)==2);
    CHECK(!recomp_aim_neighbor(AIM_RIGHT,1,0,0,0,{1,31,0},rotated,2));
}

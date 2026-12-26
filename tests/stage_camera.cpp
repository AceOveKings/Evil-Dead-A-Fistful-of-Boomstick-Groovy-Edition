#include "stage_camera.h"
#include <cstdio>

int main() {
    using namespace stage_camera;
    Snapshot now{};
    now.stage=4;
    now.generation=11;
    now.view={1,0,0,0, 0,1,0,0, 0,0,1,0, -1084,-85,-1736,1};
    now.projection[0]=520;
    now.projection[5]=-690;
    auto prior=now;
    prior.view[12]-=2;
    float x[]={520.f/320,0,0,now.view[12]*(520.f/320)};
    float y[]={0,690.f/240,0,now.view[13]*(690.f/240)};
    float w[]={0,0,1,now.view[14]};
    auto chosen=[&]() {return &select(now,prior,x,y,w,320,240);};
    if (chosen()!=&now) return 1;

    // Near Town Hall the first opaque submission can be a translated object.
    // Its W axis, focal length and even its material flag look like the world.
    x[3]+=1652.69f*x[0]; y[3]+=73.43f*y[1]; w[3]+=1252.48f;
    if (chosen()!=&now) return 2;

    // The GPU is still drawing the previous authentic world exposure.
    x[3]=prior.view[12]*x[0]; y[3]=prior.view[13]*y[1]; w[3]=prior.view[14];
    if (chosen()!=&prior) return 3;
    prior.stage=2;
    if (chosen()!=&now) return 4;
    prior.stage=now.stage;
    prior.generation--;
    if (chosen()!=&now) return 5;
    prior.generation=now.generation;
    prior.projection[0]=610;
    if (chosen()!=&now) return 6;
    if (&select(now,prior,x,y,w,0,0)!=&now) return 7;
    prior=now;
    // On a delayed turn the first visible museum prop can be translated.
    // Its axes alone identify the earlier exposure. Never use its position.
    x[3]+=1100; w[3]+=740;
    now.view[0]=0; now.view[2]=1; now.view[8]=-1; now.view[10]=0;
    if (chosen()!=&now || &select(now,prior,x,y,w,320,240,true)!=&prior) return 8;
    now=prior; now.view[12]+=1;
    if (&select(now,prior,x,y,w,320,240,true)!=&now) return 9;
    std::puts("World camera, translated props, delayed draws, stage change, reload and lens checks passed.");
}

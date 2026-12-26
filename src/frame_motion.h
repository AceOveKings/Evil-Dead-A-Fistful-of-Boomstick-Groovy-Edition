#pragma once
#include "frame_interpolation.h"
#include <cmath>

// One rigid camera transform in each direction, in source view coordinates.
// Keep the two guest exposures intact. Animated poses use the nearer exposure.
struct CameraMotion {
    float rows[3][4]{}, subject[4]{}, travel[4]{};
};
struct PresentationUniforms {
    float lens[2], phase, usable;
    float inverseGamma, oldInk, newInk, moving;
    CameraMotion forward, reverse;
};
static_assert(sizeof(PresentationUniforms)==12*16);

inline CameraMotion relativeCamera(const FrameCamera &from,const FrameCamera &to) {
    CameraMotion m{};
    bool follow=from.actor && from.actor==to.actor;
    for (int j=0;j<3;++j) {
        auto &row=m.rows[j];
        row[3]=to.v[12+j];
        for (int k=0;k<3;++k) {
            for (int i=0;i<3;++i) row[k]+=from.v[4*i+k]*to.v[4*i+j];
            row[3]-=row[k]*from.v[12+k];
        }
        if (follow) {
            m.subject[j]=from.v[12+j];
            for (int i=0;i<3;++i) {
                m.subject[j]+=from.player[i]*from.v[4*i+j];
                m.travel[j]+=(to.player[i]-from.player[i])*to.v[4*i+j];
            }
        }
    }
    const float *d=m.travel;
    if (follow && m.subject[2]>4 && m.subject[2]<85 && d[0]*d[0]+d[1]*d[1]+d[2]*d[2]<25)
        m.subject[3]=1;
    else for (int i=0;i<3;++i) m.subject[i]=m.travel[i]=0;
    return m;
}

inline bool cameraMove(PresentationUniforms &u,const FrameCamera &a,const FrameCamera &b) {
    if (!a.stage || a.stage!=b.stage || !(a.fx>0 && a.fy<0) ||
        std::abs(a.fx-b.fx)>.002f || std::abs(a.fy-b.fy)>.002f) return false;
    u.lens[0]=a.fx; u.lens[1]=a.fy;
    u.forward=relativeCamera(a,b);
    u.reverse=relativeCamera(b,a);
    const auto &r=u.forward.rows;
    float travel=0,turn=0;
    for (int j=0;j<3;++j) {
        travel+=r[j][3]*r[j][3];
        for (int k=0;k<3;++k) {
            const float delta=r[j][k]-(j==k ? 1.f : 0.f);
            turn+=delta*delta;
        }
    }
    u.moving=turn>1.e-10f || travel>1.e-6f;
    // Never reproject through a cut, a teleport or a damaged basis.
    return turn<.06f && travel<18.f*18.f;
}

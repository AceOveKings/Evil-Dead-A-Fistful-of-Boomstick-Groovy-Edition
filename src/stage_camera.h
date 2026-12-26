#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace stage_camera {
struct Snapshot {
    std::array<float,16> view,projection;
    uint64_t stage;
    float player[3];
    uint32_t actor;
    bool overlay;
    uint64_t generation;
};

// Commands can trail the game by a frame. A submitted matrix can identify
// which captured world camera drew the frame, but it may contain an object's
// local transform even on an opaque map texture. Never use it as the camera.
inline const Snapshot &select(const Snapshot &latest,const Snapshot &previous,
                              const float *x,const float *y,const float *w,
                              float halfWidth,float halfHeight,bool allowTranslation=false) {
    if (!latest.stage || previous.stage!=latest.stage || previous.generation!=latest.generation || !(halfWidth>0 && halfHeight>0))
        return latest;
    const auto matches=[&](const Snapshot &s,int rows) {
        const float sx=s.projection[0]/halfWidth, sy=-s.projection[5]/halfHeight;
        for (int i=0;i<rows;++i) {
            const float *v=s.view.data()+4*i;
            const float epsilon=i==3 ? .003f : .00001f;
            if (!(std::abs(x[i]-v[0]*sx)<epsilon && std::abs(y[i]-v[1]*sy)<epsilon &&
                  std::abs(w[i]-v[2])<epsilon)) return false;
        }
        return true;
    };
    if (matches(latest,4)) return latest;
    if (matches(previous,4)) return previous;
    // A translated prop can lead the static geometry during a turn. Use
    // its three axes only to disambiguate two real camera snapshots.
    // Neither the local offset nor the object's transform becomes a view.
    if (allowTranslation && matches(previous,3) && !matches(latest,3)) return previous;
    return latest;
}
}

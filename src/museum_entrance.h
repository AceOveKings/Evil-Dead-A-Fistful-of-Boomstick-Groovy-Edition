#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// The tour starts looking into the lobby. The entrance is a separate shot
// so the visitor never crosses the map boundary or fires the exit trigger.
namespace museum_entry {
constexpr float width=10.78f, height=20.64f; // one leaf, in EDMap3 units
constexpr float latch=.52f, duration=3.12f;

inline float saturate(float x) { return std::max(0.f,std::min(1.f,x)); }
inline float ease(float x) {
    x=saturate(x);
    return x*x*(3.f-2.f*x);
}
struct Point { float x,z; };
struct Shot {
    float distance, eye, exposure, lobby;
    Point edge[2];
    static Shot at(float t) {
        const float approach=ease(t/1.5f), walk=ease((t-1.23f)/1.89f);
        Shot s{34.f-6.f*approach-40.f*walk,11.4f+.6f*walk,
               ease(t/.32f),ease((t-1.25f)/1.55f),{}};
        for (int i=0;i<2;++i) {
            const float angle=(i ? 1.50f : 1.54f)*ease((t-.62f-.10f*i)/1.66f);
            // Both free edges pivot away from the lens about fixed outer jambs.
            s.edge[i]={(i ? 1.f : -1.f)*width*(1.f-std::cos(angle)),width*std::sin(angle)};
        }
        return s;
    }
};
struct Opening {
    float elapsed=0;
    bool active() const { return elapsed<duration; }
    bool advance(float dt) {
        const bool before=elapsed<latch;
        elapsed=std::min(duration,elapsed+std::max(dt,0.f));
        return before && elapsed>=latch;
    }
};
void bind(const uint8_t *graphics,unsigned bytes);
void draw(uint32_t *pixels,int w,int h,float elapsed);
}

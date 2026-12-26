#pragma once

#ifdef __cplusplus
#include <algorithm>
#include <cmath>

namespace ash_forelock {
constexpr unsigned rings = 10, sides = 8;
struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec operator*(float f) const { return {x*f,y*f,z*f}; }
    float dot(Vec b) const { return x*b.x+y*b.y+z*b.z; }
    Vec unit() const { return *this * (1.f/std::sqrt(std::max(.000001f,dot(*this)))); }
};

inline Vec jointPoint(const float *m, Vec p) {
    return {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3], m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],
            m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};
}
struct Pose { Vec root, right, up, forward, hands; };
inline Pose pose(const float *world, const float *head, const float *gunHand, const float *sawHand) {
    auto direction = [world](Vec v) -> Vec {
        return {world[0]*v.x+world[4]*v.y+world[8]*v.z, world[1]*v.x+world[5]*v.y+world[9]*v.z,
                world[2]*v.x+world[6]*v.y+world[10]*v.z};
    };
    Vec root = jointPoint(head,{-.076f,11.115f,.473f});
    Vec hands = (jointPoint(gunHand,{4.16f,8.99f,.04f}) +
                 jointPoint(sawHand,{-4.16f,9.04f,-.20f}))*.5f;
    return {direction(root)+Vec{world[12],world[13],world[14]},
            direction({head[0],head[4],head[8]}).unit(), direction({head[1],head[5],head[9]}).unit(),
            direction({head[2],head[6],head[10]}).unit(), direction(hands-root)};
}

// A damped spring in head space. It sees the actual animated pose in every
// clip, including the upper-body recoil of an attack made while standing.
struct Spring {
    Pose previous{};
    Vec bend{}, velocity{};
    double time = -1.;
    bool frozen = false;
    void update(const Pose &p, double now, bool paused) {
        const float dt = float(now-time);
        Vec travel = p.root-previous.root;
        if (time < 0 || dt < 0 || dt > .25f || travel.dot(travel) > 144.f) {
            bend = velocity = {};
        } else if (!paused && !frozen) {
            if (dt < .002f) return;
            Vec drive = (travel+(p.hands-previous.hands)*.17f)*(1.f/dt);
            float yaw = std::atan2(p.forward.dot(previous.right),p.forward.dot(previous.forward))/dt;
            float pitch = std::atan2(p.forward.dot(previous.up),p.forward.dot(previous.forward))/dt;
            float roll = p.up.dot(previous.right)/dt;
            auto limit = [](float value,float lo,float hi) { return std::max(lo,std::min(hi,value)); };
            Vec target{
                limit(-.006f*drive.dot(p.right)-.032f*yaw-.021f*roll,-.125f,.125f),
                limit(-.005f*drive.dot(p.up)-.014f*pitch,-.053f,.053f),
                limit(-.005f*drive.dot(p.forward)+.012f*pitch,-.011f,.085f)
            };
            // Closed-form integration for a constant drive over this frame.
            // No frame-count damping or simulation substeps.
            constexpr float damping = 10.f, frequency = 14.f;
            float fade = std::exp(-damping*dt), c = std::cos(frequency*dt), s = std::sin(frequency*dt)/frequency;
            Vec error = bend-target;
            bend = target + (error*(c+damping*s)+velocity*s)*fade;
            velocity = (velocity*(c-damping*s)-error*((damping*damping+frequency*frequency)*s))*fade;
        }
        // Track the pose while paused and rebase on resume.
        previous = p;
        time = now;
        frozen = paused;
    }
    Vec offset(unsigned ring) const {
        float t = float(ring)/float(rings-1);
        float free = t*t*(2.f-t);
        // The forehead rises towards the nose and brow. Keep the swinging
        // tip on the outside of that surface as it moves inward or downward.
        float clear = std::max(0.f,.98f*bend.x-1.12f*bend.y);
        return {free*bend.x,free*bend.y,free*(clear+std::max(-.009f,bend.z))};
    }
};
}
extern "C" {
#endif
void recomp_animate_ash_forelock(void *vertices, unsigned count, const float *world, const float *bones, int paused);
#ifdef __cplusplus
}
#endif

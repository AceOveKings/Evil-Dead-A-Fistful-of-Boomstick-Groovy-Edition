#pragma once
#include <array>
#include <chrono>
#include <cstdint>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace lightning {
using Point=std::array<float,3>;
using Clip=std::array<float,4>;
struct Blade { Point guard, middle, tip; };
struct Impact { Point center; uint64_t start=0; };
struct Effects {
    bool attached=false;
    Blade blade{};
    std::array<Impact,4> sparks{};
    unsigned next=0;
};
inline uint64_t millis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline bool swordHit(unsigned slot,unsigned attack) {
    return slot==10 && (attack==36 || attack==53 || attack==54);
}
// Points down the curved edge of the disc's swrd mesh in prop space.
inline Blade transform(const float *m) {
    auto point=[&](float x,float y,float z) {
        Point p;
        for (unsigned i=0;i<3;++i) p[i]=m[12+i]+x*m[i]+y*m[4+i]+z*m[8+i];
        return p;
    };
    return {point(.20f,-.08f,-.44f),point(2.59f,-.13f,-.54f),point(4.99f,-.22f,-1.63f)};
}
bool equipped();
const Effects &current();
// Clip-space endpoints also allow the gallery to use its own camera.
void draw(ID3D11Device *,ID3D11DeviceContext *,float aspect,
          const Clip &guard,const Clip &middle,const Clip &tip,float burst=0);
}

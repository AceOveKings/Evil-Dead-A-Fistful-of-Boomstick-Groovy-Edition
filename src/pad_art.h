#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// One master for the launcher, GDI overlays and D3D frontend. Order is the
// title's physical A, B, X, Y. The shapes remain distinct without color.
namespace pad_art {
constexpr unsigned side=128;
inline float saturate(float x) { return std::min(1.f,std::max(0.f,x)); }
inline uint32_t mix(uint32_t a,uint32_t b,float t) {
    auto part=[&](int k){ return unsigned(((a>>k)&255)*(1-t)+((b>>k)&255)*t+.5f)<<k; };
    return part(0)|part(8)|part(16);
}
inline uint32_t pixel(int id,float x,float y) {
    constexpr uint32_t ink[]={0x71bbff,0xff695e,0xff95d4,0x64f3bd};
    const float radius=std::sqrt(x*x+y*y);
    if (radius>1.f) return 0;
    const float edge=saturate((.974f-radius)*64+.5f);
    const float light=saturate(.54f-.46f*y-.22f*x);
    uint32_t rgb=mix(0x090a12,0x232538,light);
    rgb=mix(rgb,mix(0x161625,0xb6bac6,light),saturate((radius-.819f)*38));
    rgb=mix(rgb,0x090912,saturate((radius-.911f)*48));
    const float glow=saturate(1.f-((x+.26f)*(x+.26f)*1.52f+(y+.57f)*(y+.57f)*5.3f));
    rgb=mix(rgb,0xc7d5ed,.22f*glow*glow);
    const float u=std::abs(x),v=std::abs(y);
    float dist;
    switch (id) {
    case 0: dist=std::max(std::abs(u-v)*.7071f,(u+v-.89f)*.7071f)-.099f; break;
    case 1: dist=std::abs(radius-.531f)-.089f; break;
    case 2: dist=std::abs(std::max(u,v)-.446f)-.085f; break;
    default: dist=std::abs(std::max(.8660254f*u-.5f*y-.321f,y-.444f))-.082f; break;
    }
    rgb=mix(rgb,0x080911,saturate((.04f-dist)*50));
    rgb=mix(rgb,mix(ink[id],0xffffff,light*.13f),saturate(.5f-dist*64));
    return rgb|(uint32_t(edge*255+.5f)<<24);
}
inline void face(uint32_t *pixels,int id,bool premultiplied=false) {
    for (unsigned y=0;y<side;y++) for (unsigned x=0;x<side;x++) {
        uint32_t c=pixel(id,2*(x+.5f)/side-1,2*(y+.5f)/side-1);
        pixels[y*side+x]=premultiplied ? (c&0xff000000u)|mix(0,c,(c>>24)/255.f) : c;
    }
}
}

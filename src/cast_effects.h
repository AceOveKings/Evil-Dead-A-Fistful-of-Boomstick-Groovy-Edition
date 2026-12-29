#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

// The title has no world camera or depth buffer. Draw the discharge on
// the completed menu and shake only that frame, never the desktop window.
namespace miscast {
// Both sound tracks and the handoff end on the last sample of the miscast.
constexpr unsigned durationMs=6688;
constexpr unsigned fadeMs=260;

// Dim the menu from the selection itself, even while Windows is still
// starting the other game. The dialogue and lightning have their own clock.
constexpr unsigned selectionLight(uint64_t ms) {
    constexpr unsigned dimMs=800;
    return ms>=dimMs ? 160 : 255-unsigned(ms)*95/dimMs;
}

constexpr unsigned sceneGain(unsigned ms,bool ready) {
    if (ms<3900) return 256;
    if (ms<4900) return 256-(ms-3900)*96/1000;
    // Only fade over the tail of the last strike. A slower machine keeps
    // showing the moving fog until the cabin title screen is ready.
    if (!ready || ms<durationMs-fadeMs) return 160;
    if (ms>=durationMs) return 0;
    return 160-(ms-(durationMs-fadeMs))*160/fadeMs;
}

struct Strike {
    unsigned ms;
    float strength, x0,y0,x1,y1;
};
// Milliseconds in the two-attempt dialogue. The second take starts at 1948.
constexpr Strike strikes[]={
    {   0,.45f,-.02f,.30f,.42f,.15f},
    { 972,.40f, .57f,.22f,1.02f,.42f},
    {1948,.72f,1.02f,.33f,-.02f,.39f},
    {2950,.47f, .22f,-.02f,.05f,1.02f},
    {3980,.62f, .88f,1.02f,.56f,.18f},
    {4390,1.0f,-.02f,.60f,1.02f,.25f},
    {5460,.77f, .47f,.19f,1.02f,.83f},
    {5880,.55f,-.02f,.77f,.56f,.28f}
};

struct Point { float x,y; };

struct Bolt {
    uint32_t *pixels;
    int w,h;
    unsigned seed;
    float random() {
        seed=seed*1664525u+1013904223u;
        return float(seed>>8)/8388608.f-1;
    }

    // Same cold blue corona and white-hot core as the electric sword.
    // Cache the falloff so a long bolt costs only its narrow screen strip.
    struct Ink { unsigned r,g,b; };
    void line(Point a,Point b,float power,float thickness) {
        static const auto profile=[] {
            std::array<Ink,256> ink{};
            for (int i=0;i<256;++i) {
                float d=i/16.f, core=std::exp(-d*d), glow=std::exp(-.24f*d);
                ink[i]={unsigned(335*core+28*glow),unsigned(386*core+87*glow),unsigned(416*core+202*glow)};
            }
            return ink;
        }();
        bool vertical=std::abs(a.y-b.y)>std::abs(a.x-b.x);
        if (vertical) { std::swap(a.x,a.y); std::swap(b.x,b.y); }
        if (a.x>b.x) std::swap(a,b);
        if (b.x-a.x<.01f) return;
        float slope=(b.y-a.y)/(b.x-a.x);
        float radius=std::max(.55f,h/720.f*thickness)*std::sqrt(1+slope*slope);
        int limit=vertical?w:h, end=std::min(vertical?h:w,int(std::ceil(b.x)));
        unsigned alpha=unsigned(256*power);
        for (int x=std::max(0,int(std::ceil(a.x)));x<end;++x) {
            float y=a.y+slope*(x-a.x);
            const int last=std::min(limit-1,int(y+16*radius));
            for (int j=std::max(0,int(y-16*radius));j<=last;++j) {
                unsigned i=unsigned(std::abs(j-y)*(16/radius));
                if (i>=profile.size()) continue;
                uint32_t &c=pixels[vertical?size_t(x)*w+j:size_t(j)*w+x];
                auto add=[&](unsigned shift,unsigned value){
                    return std::min(255u,((c>>shift)&255u)+(value*alpha>>8))<<shift;
                };
                auto ink=profile[i];
                c=(c&0xff000000u)|add(16,ink.r)|add(8,ink.g)|add(0,ink.b);
            }
        }
    }

    void fork(Point a,Point b,float power,float thickness,int depth,bool main) {
        if (!depth) { line(a,b,power,thickness); return; }
        float dx=b.x-a.x, dy=b.y-a.y, t=.5f+.12f*random();
        float bend=random()*(depth>=6?.085f:.22f);
        Point p{a.x+t*dx-bend*dy,a.y+t*dy+bend*dx};
        fork(a,p,power,thickness,depth-1,main);
        if (main && depth>=3 && depth<=6 && random()>.08f) {
            float side=random()<0 ? -.64f : .64f;
            Point tip{p.x+.44f*dx-side*dy,p.y+.44f*dy+side*dx};
            fork(p,tip,power*.66f,thickness*.65f,depth-1,false);
        }
        fork(p,b,main ? power : power*.83f,thickness,depth-1,main);
    }
};

inline void shake(uint32_t *pixels,int w,int h,int dx,int dy) {
    if (!dx && !dy) return;
    // Copy in travel order, extending the outermost pixels into the margin.
    for (int row=0;row<h;++row) {
        int y=dy>0 ? h-1-row : row;
        auto src=pixels+size_t(std::max(0,std::min(h-1,y-dy)))*w;
        auto dst=pixels+size_t(y)*w;
        if (dy && src==dst) continue;
        std::memmove(dst+std::max(dx,0),src+std::max(-dx,0),(w-std::abs(dx))*sizeof(uint32_t));
        if (dx>0) std::fill_n(dst,dx,dst[dx]);
        if (dx<0) std::fill_n(dst+w+dx,-dx,dst[w+dx-1]);
    }
}

inline void draw(uint32_t *pixels,int w,int h,unsigned ms) {
    if (w<64 || h<64 || h>4*w || ms>=durationMs) return;
    float dx=0,dy=0;
    for (const auto &hit:strikes) {
        unsigned age=ms-hit.ms;
        if (age>620) continue;
        float force=hit.strength*std::exp(-float(age)/170.f);
        dx+=force*std::cos(age*.071f);
        dy+=force*std::sin(age*.095f+1.1f);
    }
    shake(pixels,w,h,int(std::round(dx*h*.010f)),int(std::round(dy*h*.008f)));
    for (const auto &hit:strikes) {
        unsigned age=ms-hit.ms;
        if (age>=740) continue;
        // An initial leader, short restrikes and a dim lingering channel.
        float envelope=(1-age/740.f);
        float power=(.5f+hit.strength)*envelope*envelope;
        unsigned tick=age/88;
        Bolt bolt{pixels,w,h,0x22ec71d+hit.ms*1951+tick*7177};
        Point a{hit.x0*w,hit.y0*h},b{hit.x1*w,hit.y1*h};
        bolt.fork(a,b,power*(tick%2 ? .56f : 1.f),.85f+hit.strength*.64f,7,true);
    }
}
}

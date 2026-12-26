#include "museum_entrance.h"
#include "bc1.h"
#include <atomic>
#include <sstream>

namespace museum_entry {
namespace {
struct Texture {
    int w,h;
    std::vector<uint32_t> data;
    Texture(const uint8_t *src,int width,int height):w(width),h(height),data(w*h) {
        std::istringstream blocks(std::string(reinterpret_cast<const char*>(src),w*h/2));
        readBc1(blocks,w,data,h);
    }
    static uint32_t lerp(uint32_t a,uint32_t b,unsigned f) {
        return ((((a&0xff00ff)*(256-f)+(b&0xff00ff)*f)>>8)&0xff00ff) |
               ((((a&0xff00)*(256-f)+(b&0xff00)*f)>>8)&0xff00);
    }
    uint32_t sample(float u,float v) const {
        int x=int(saturate(u)*(w-1)*256), y=int(saturate(v)*(h-1)*256);
        const int i=(y>>8)*w+(x>>8), dx=(x>>8)<w-1, dy=(y>>8)<h-1 ? w : 0;
        return lerp(lerp(data[i],data[i+dx],x&255),lerp(data[i+dy],data[i+dy+dx],x&255),y&255);
    }
};
struct Doorway {
    // The original lobby draw uses materials 136, 123, 107 and 248.
    // Keep just these four decoded surfaces, independent of the guest heap.
    Texture leaf,stone,trim,sign;
    explicit Doorway(const uint8_t *map):leaf(map+0x80ec00,256,256),stone(map+0x7d3e80,128,256),
        trim(map+0x773b80,128,256),sign(map+0xa6bf80,128,64) {}
};
std::atomic<const Doorway*> entrance{nullptr};

uint32_t light(uint32_t c,float r,float g,float b) {
    auto channel=[](unsigned v,float gain){ return std::min(255u,unsigned((v&255)*gain)); };
    return 0xff000000u | (channel(c>>16,r)<<16) | (channel(c>>8,g)<<8) | channel(c,b);
}
void dim(uint32_t *pixels,int n,float value) {
    const unsigned a=unsigned(value*256);
    if (!a) std::fill_n(pixels,n,0xff000000u);
    else if (a!=256) for (int i=0;i<n;++i) pixels[i]=0xff000000u | Texture::lerp(0,pixels[i],a);
}

enum class Face { door, pillar, reveal, lintel, sill, exit };
struct View {
    uint32_t *pixels;
    int w,h;
    Shot shot;
    const Doorway &art;
    float focal;

    // Intersect each column ray with the upright face. Recompute depth
    // across the swing so the windows, handles and rails stay in perspective
    // even as the lens goes between the leaves.
    void face(Point a,Point b,float low,float high,Face surface) const {
        a.z+=shot.distance; b.z+=shot.distance;
        constexpr float nearPlane=.08f;
        if (a.z<=nearPlane && b.z<=nearPlane) return;
        auto clip=[=](Point &p,Point q) {
            if (p.z<nearPlane) {
                p.x+=(q.x-p.x)*(nearPlane-p.z)/(q.z-p.z);
                p.z=nearPlane;
            }
        };
        Point l=a,r=b;
        clip(l,r);clip(r,l);
        auto project=[&](Point p){return std::max(0,std::min(w,int(std::ceil(w*.5f+focal*p.x/p.z-.5f))));};
        const int left=project(l),right=project(r);
        const float dx=b.x-a.x,dz=b.z-a.z;
        for (int x=std::min(left,right);x<std::max(left,right);++x) {
            const float ray=(x+.5f-w*.5f)/focal;
            const float u=saturate((ray*a.z-a.x)/(dx-ray*dz));
            const float z=a.z+dz*u;
            if (z<nearPlane) continue;
            const float scale=focal/z;
            const float y0=h*.5f+(shot.eye-high)*scale, y1=h*.5f+(shot.eye-low)*scale;
            const int top=std::max(0,int(std::ceil(y0-.5f))),bottom=std::min(h,int(std::ceil(y1-.5f)));
            const float inv=1.f/(y1-y0);
            const float rim=1.f-.62f*ease((u-.81f)*5.3f);
            const float falloff=1.f-.68f*std::abs(dz)/width;
            for (int y=top;y<bottom;++y) {
                const float v=(y+.5f-y0)*inv;
                uint32_t c;
                if (surface==Face::door) {
                    // Split the door's UVs at the upper rail, as in object 270.
                    const float texV=v<.044f ? v : v<.208f ? .61f-(v-.044f)*1.28f :
                                     v<.472f ? .035f+(v-.208f)*1.34f : .389f+(v-.472f)*1.16f;
                    const float pane=ease((v-.19f)*31)*ease((.495f-v)*31)*ease((.95f-u)*8);
                    const float pool=ease(1.f-std::abs(v-.41f)*1.67f)*(1.f-.64f*u);
                    const float bevel=u<.009f ? .32f : u<.017f ? 1.38f : 1.f;
                    const float k=bevel*(.55f+.45f*rim)*falloff;
                    c=light(art.leaf.sample(u,texV),k*(.35f+.24f*pool+.28f*pane),
                            k*(.48f+.56f*pool+.44f*pane),k*(.51f+.28f*pool+.30f*pane));
                } else if (surface==Face::exit) {
                    c=light(art.sign.sample(u,v),1.48f,1.45f,1.32f);
                } else {
                    const bool pillar=surface==Face::pillar;
                    const float k=(pillar ? .65f*rim : surface==Face::reveal ? .25f :
                                   surface==Face::sill ? .43f : .60f)*(.75f+.25f*ease(v*7));
                    const auto texel=pillar ? art.stone.sample(u,v) : art.trim.sample(u,.16f+.29f*v);
                    c=light(texel,k*.51f,k*.72f,k*.75f);
                }
                pixels[y*w+x]=c;
            }
        }
    }
    void paint() const {
        // Keep the loaded lobby behind the aperture. Open onto darkness
        // first, then let the actual room come up as the camera steps in.
        const float z=std::max(.01f,shot.distance);
        const int side=std::max(0,int(w*.5f-width*focal/z));
        const int top=std::max(0,int(h*.5f-(height-shot.eye)*focal/z));
        const int bottom=std::min(h,int(h*.5f+shot.eye*focal/z)+1);
        for (int y=0;y<h;++y) {
            auto *row=pixels+y*w;
            if (y<top || y>=bottom || !shot.lobby) dim(row,w,0);
            else {
                dim(row,side,0);
                dim(row+side,w-side*2,shot.lobby);
                dim(row+w-side,side,0);
            }
        }
        for (int i=0;i<2;++i) {
            const float sign=i ? 1.f : -1.f;
            const float hinge=sign*width,outer=hinge+sign*5.9f;
            face(shot.edge[i],{hinge,0},0,height,Face::door);
            face({hinge,0},{hinge,-1.2f},0,height,Face::reveal);
            face({hinge,-1.2f},{outer,-1.2f},0,height,Face::pillar);
        }
        face({-17.1f,-1.27f},{17.1f,-1.27f},height,height+2.7f,Face::lintel);
        face({-17.4f,-1.42f},{17.4f,-1.42f},height+2.7f,height+3.12f,Face::sill);
        face({-width,0},{width,0},-.34f,0,Face::sill);
        face({-2.65f,-1.5f},{2.65f,-1.5f},height+.32f,height+2.46f,Face::exit);
        dim(pixels,w*h,shot.exposure);
    }
};
}

void bind(const uint8_t *graphics,unsigned bytes) {
    if (!graphics || bytes!=0xb7d240) return;
    static const Doorway art(graphics);
    entrance.store(&art);
}
void draw(uint32_t *pixels,int w,int h,float elapsed) {
    const auto *art=entrance.load();
    if (elapsed>=duration || w<=0 || h<=0) return;
    const auto shot=Shot::at(elapsed);
    if (!art || elapsed<=0) { dim(pixels,w*h,shot.lobby);return; }
    View{pixels,w,h,shot,*art,std::min(1.03f*h,.83f*w)}.paint();
}
}

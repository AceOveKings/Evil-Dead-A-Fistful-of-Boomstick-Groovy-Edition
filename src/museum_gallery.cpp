#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <vector>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "museum_gallery.h"
#include "museum_entrance.h"
#include "museum_lighting_shaders.h"
#include "debug_menu.h"
#include "achievements.h"
#include "story_progress.h"
extern "C" {
#include "kernel/nv2a_vsh_interp.h"
ptrdiff_t xbox_GetMemoryOffset(void);
}

namespace {
using Vertex=MuseumVertex;
static_assert(sizeof(Vertex)==24);

// SFX's fair-weather and lightning meshes fade out near the horizon. Bring
// both over the tour skylight, retaining the original colours and flash timing.
void closeMuseumSky(uint8_t *map) {
    auto *clouds=reinterpret_cast<Vertex*>(map+0xb914);
    auto *storm=reinterpret_cast<Vertex*>(map+0x14974);
    if (std::abs(clouds[0].y-94.438f)>.01f || std::abs(storm[0].y-94.4f)>.01f) return;
    auto cap=[](Vertex *v,unsigned perHalf,float top) {
        // Two adjoining cloud tiles originally alternate every 30 degrees.
        // Group their six sectors into one half each and project the pair
        // across the roof so the texture doesn't pinch at the centre.
        constexpr float arc=3.14159265f/6.f;
        for (unsigned i=0;i<2*perHalf;++i) {
            auto &p=v[i];
            const int half=i>=perHalf;
            const int sector=std::lround((std::atan2(p.x,p.z)/arc-half)*.5f);
            const float angle=((sector+6)%6+half*6+std::round(p.u*2.f)*.5f)*arc;
            float radius=1422.f;
            if (p.y>top) {
                radius=0;
                p.y=1200;
            } else if (p.y>150) {
                radius=450;
                p.y=1100;
            } else if (p.y>0) {
                radius=910;
                p.y=750;
            }
            p.x=radius*std::sin(angle);
            p.z=radius*std::cos(angle);
            p.u=(half ? .004f : .996f)-p.x/1440.f;
            p.v=.5f+p.z/1440.f;
            p.color|=0xff000000u;
        }
    };
    cap(clouds,108,200.f);
    cap(storm,144,450.f);
}

// Keep the inspection mesh and the GPU lighting stream independent. A zero
// normal uses the geometric surface on architecture and hard-edged displays.
struct RenderVertex { Vertex base; uint32_t normal; };
static_assert(sizeof(RenderVertex)==28);
using Point2=std::array<float,2>;
constexpr size_t maxWings=4;
struct ClearedGroup { unsigned offset,count,firstX; };

struct Gallery {
    unsigned graphicsBytes{}, side{}, levels{};
    std::vector<unsigned> anchors;
    std::vector<ClearedGroup> cleared;
    std::vector<MuseumExhibit> stations;
    std::vector<std::vector<Point2>> rooms;
    std::vector<MuseumMesh> meshes;
    std::vector<std::vector<uint32_t>> modelNormals;
    std::vector<uint8_t> atlas, standardAtlas;

    bool load() {
        std::ifstream in("media/museum/gallery.bin",std::ios::binary);
        auto read=[&](void *p,size_t n){ return bool(in.read(static_cast<char*>(p),n)); };
        unsigned header[8];
        if (!read(header,sizeof header)) return false;
        const bool npcWing=!memcmp(header,"MUG7",4);
        const bool upstairs=npcWing || !memcmp(header,"MUG6",4);
        const bool dualArtwork=upstairs || !memcmp(header,"MUG5",4);
        rooms.resize(npcWing ? maxWings : upstairs ? 3 : 2);
        const bool hasOrigin=dualArtwork || !memcmp(header,"MUG4",4);
        if ((!hasOrigin && memcmp(header,"MUG3",4)) || !header[2] || header[2]>512 || header[6]>1024 ||
            !header[7] || header[7]>128 || header[3]!=2*(header[7]+rooms.size()) || (npcWing ? header[4]!=4608 : header[4]!=2048 && header[4]!=4096) || header[5]!=8) return false;
        graphicsBytes=header[1]; side=header[4]; levels=header[5];
        anchors.resize(header[2]);
        cleared.resize(header[6]);
        if (!read(anchors.data(),anchors.size()*4) || !read(cleared.data(),cleared.size()*sizeof(ClearedGroup))) return false;
        for (auto &room:rooms) {
            unsigned count;
            if (!read(&count,4) || count<3 || count>32) return false;
            room.resize(count);
            if (!read(room.data(),count*sizeof(Point2))) return false;
        }
        stations.resize(header[7]);
        for (auto &s:stations) {
            std::array<float,8> values{};
            if (!read(values.data(),sizeof values)) return false;
            s={values[0],values[1],values[2],values[3],values[4],values[5],values[6],values[7]};
            if (npcWing && !read(&s.recollection,4)) return false;
            s.royal=(s.recollection & 0x80000000u)!=0;
            s.recollection&=0x7fffffffu;
            if (s.recollection>3) return false;
            // Upstairs figures (including the dog) need tilt-aware inspection bounds.
            s.creature=upstairs && s.floor>48.f;
            for (auto field:{&s.title,&s.caption,&s.description,&s.stats,&s.origin}) {
                if (field==&s.origin && !hasOrigin) break;
                unsigned n;
                if (!read(&n,4) || n>1024 || (!n && field!=&s.origin)) return false;
                if (!n) continue;
                std::string text(n,'\0');
                if (!read(&text[0],n)) return false;
                field->assign(text.begin(),text.end());
            }
            // Existing installations can keep a gallery baked before the arc.
            if (s.title==L"Electric Sword" && s.description.find(L"At rest, the electric sword")==0)
                s.description=L"A thin bolt of lightning runs from the guard to the tip. When Ash lands a blow, sparks jump from the blade to the unlucky Deadite.";
        }
        meshes.resize(header[3]);
        for (auto &mesh:meshes) {
            unsigned n[2];
            if (!read(n,sizeof n) || !n[0] || n[0]>65535 || n[1]>196605 || n[1]%3) return false;
            mesh.vertices.resize(n[0]); mesh.indices.resize(n[1]);
            if (!read(mesh.vertices.data(),n[0]*sizeof(Vertex)) || !read(mesh.indices.data(),n[1]*2) ||
                std::any_of(mesh.indices.begin(),mesh.indices.end(),[&](uint16_t i){return i>=n[0];})) return false;
            const auto &first=mesh.vertices.front();
            mesh.low=mesh.high={first.x,first.y,first.z};
            for (auto &v:mesh.vertices) {
                const float p[]={v.x,v.y,v.z};
                for(int j=0;j<3;++j) {mesh.low[j]=std::min(mesh.low[j],p[j]);mesh.high[j]=std::max(mesh.high[j],p[j]);}
            }
            for (auto &v:mesh.vertices) {
                float x=v.x-(mesh.low[0]+mesh.high[0])*.5f,y=v.y-(mesh.low[1]+mesh.high[1])*.5f,z=v.z-(mesh.low[2]+mesh.high[2])*.5f;
                mesh.radius=std::max(mesh.radius,std::sqrt(x*x+y*y+z*z));
            }
        }
        size_t bytes=0;
        for (unsigned m=0;m<levels;++m) bytes+=(side>>m)*(side>>m)/2;
        atlas.resize(bytes);
        if (!read(atlas.data(),bytes)) return false;
        if (dualArtwork) {
            uint32_t runs,previousEnd=0;
            if (!read(&runs,4) || runs>bytes/8) return false;
            standardAtlas=atlas;
            for (uint32_t i=0;i<runs;++i) {
                uint32_t at,length;
                if (!read(&at,4) || !read(&length,4) || at<previousEnd || at>bytes ||
                    !length || length>bytes-at || (at|length)%8 || !read(standardAtlas.data()+at,length)) return false;
                previousEnd=at+length;
            }
        }
        modelNormals.resize(stations.size());
        if (upstairs && in.peek()!=std::char_traits<char>::eof()) {
            char kind[4];
            if (!read(kind,sizeof kind) || memcmp(kind,"NRM1",4)) return false;
            for (size_t i=0;i<stations.size();++i) {
                uint32_t n=0;
                if (!read(&n,4) || (n && n!=meshes[i].vertices.size())) return false;
                modelNormals[i].resize(n);
                if (n && !read(modelNormals[i].data(),n*sizeof(uint32_t))) return false;
            }
        }
        return true;
    }
};
const Gallery *collection() {
    static Gallery g;
    static const bool ok=g.load();
    return ok ? &g : nullptr;
}
std::atomic<unsigned> base{};

// The lobby skeleton is EDMap3 object 318. Its skull, teeth and vertebrae
// share two contiguous vertex batches with the stationary ribs and tail.
// Capture only the moving positions from the tour's in-memory graphics.
struct MuseumRex {
    struct Point { float x,y,z; };
    struct BoneVertex { unsigned offset; Point rest; };
    std::vector<BoneVertex> bones;
    std::minstd_rand rng;
    float wait{},time{},side{},size{};

    void bind(const uint8_t *map,unsigned bytes) {
        bones.clear();
        constexpr unsigned start=0x445bac, count=2577+177;
        if (bytes<start+count*sizeof(Vertex)) return;
        auto match=[&](unsigned i,unsigned firstX) {
            unsigned x;
            memcpy(&x,map+start+i*sizeof(Vertex),sizeof x);
            return x==firstX;
        };
        if (!match(0,0x44943bfe) || !match(1583,0x4493cda5) ||
            !match(2577,0x4492d342) || !match(count-1,0x4493e5c5)) return;
        for (unsigned i=0;i<count;++i) {
            const unsigned offset=start+i*unsigned(sizeof(Vertex));
            Point p;
            memcpy(&p,map+offset,sizeof p);
            if (p.z<1150.f && p.y>90.f) bones.push_back({offset,p});
        }
        if (bones.size()!=579) { bones.clear(); return; }
        // Keep the tour independent of the campaign's random numbers.
        rng.seed(unsigned(GetTickCount64()));
        wait=std::uniform_real_distribution<float>(5.f,120.f)(rng);
        time=0;
    }

    static float smooth(float t) {
        t=std::max(0.f,std::min(1.f,t));
        return t*t*(3.f-2.f*t);
    }
    struct Joint {
        Point pivot;
        float cy,sy,cp,sp;
        Joint(Point p,float yaw,float pitch):pivot(p),cy(std::cos(yaw)),sy(std::sin(yaw)),
            cp(std::cos(pitch)),sp(std::sin(pitch)) {}
        Point turn(Point p,float weight) const {
            const float x=p.x-pivot.x,y=p.y-pivot.y,z=p.z-pivot.z;
            const float depth=y*sp+z*cp;
            return {p.x+weight*(x*cy-depth*sy-x),p.y+weight*(y*cp-z*sp-y),
                    p.z+weight*(x*sy+depth*cy-z)};
        }
    };

    void tick(uint8_t *map,float dt,bool inLobby,const float *eye,const float *target) {
        if (bones.empty() || !(dt>0.f)) return;
        if (wait>0.f) {
            if (!inLobby) return;
            // Count only time looking toward the skull in the rotunda.
            const float dx=1182.f-eye[0],dy=100.f-eye[1],dz=1132.f-eye[2];
            const float x=target[0]-eye[0],y=target[1]-eye[1],z=target[2]-eye[2];
            const float dot=dx*x+dy*y+dz*z;
            if (dot<=0.f || dot*dot<.75f*(x*x+y*y+z*z)*(dx*dx+dy*dy+dz*dz)) return;
            wait-=dt;
            if (wait>0.f) return;
            side=std::bernoulli_distribution(.5)(rng) ? 1.f : -1.f;
            size=std::uniform_real_distribution<float>(.84f,1.06f)(rng);
        }

        // Finish the glance even when the visitor turns away.
        time+=dt;
        if (time>=4.8f) {
            for (const auto &v:bones) memcpy(map+v.offset,&v.rest,sizeof v.rest);
            time=0;
            wait=std::uniform_real_distribution<float>(95.f,210.f)(rng);
            return;
        }
        auto ease=[&](float a,float b) { return smooth((time-a)/(b-a)); };
        const float yaw=side*size*(.38f*ease(.16f,1.08f)-.67f*ease(1.72f,3.f)+.29f*ease(3.7f,4.8f));
        const float pitch=-.15f*ease(0,.88f)+.08f*ease(1.48f,2.24f)
                          -.12f*ease(2.24f,3.22f)+.19f*ease(3.62f,4.8f);
        const Joint skull({1181.f,102.4f,1139.f},yaw*.72f,pitch*.68f);
        const Joint neck({1179.f,100.f,1150.f},yaw*.28f,pitch*.32f);
        for (const auto &v:bones) {
            // Rigid through the jaw. Blend the two joints down the neck.
            const float z=v.rest.z;
            Point p=skull.turn(v.rest,smooth((1146.f-z)/6.f));
            p=neck.turn(p,smooth((1150.f-z)/5.f));
            memcpy(map+v.offset,&p,sizeof p);
        }
    }
} rex;

using Float4=std::array<float,4>;
constexpr std::array<float,3> galleryOrigin{1176.f,60.f,1050.f};

struct Camera {
    std::array<Float4,4> matrix{};
    std::array<float,3> eye{};

    bool read(const Nv2aSurface &surface) {
        std::array<float,16> view{},projection{};
        const auto mem=xbox_GetMemoryOffset();
        memcpy(view.data(),reinterpret_cast<const void*>(mem+0x1651df4),sizeof view);
        memcpy(projection.data(),reinterpret_cast<const void*>(mem+0x1370340),sizeof projection);
        if (!(projection[0]>1 && projection[5]<-1 && projection[11]==1 && projection[14]>0)) return false;
        const double maxDepth=((surface.format>>4)&15)==1 ? 65535. : 16777215.;
        const double sx=2.*surface.aa_sx*projection[0]/surface.width;
        const double sy=-2.*surface.aa_sy*projection[5]/surface.height;
        const double sz=1.-projection[10]/maxDepth;
        for (int i=0;i<4;++i) {
            double x=view[i*4],y=view[i*4+1],z=view[i*4+2];
            if (i==3) {
                for (int k=0;k<3;++k) {
                    x+=double(galleryOrigin[k])*view[k*4];
                    y+=double(galleryOrigin[k])*view[k*4+1];
                    z+=double(galleryOrigin[k])*view[k*4+2];
                }
            } else {
                eye[i]=float(-(x*view[12]+y*view[13]+z*view[14]));
            }
            matrix[i]={float(x*sx),float(y*sy),float(z*sz-(i==3 ? projection[14]/maxDepth : 0.)),float(z)};
        }
        return true;
    }

    bool readSubmitted(const Nv2aSurface &s) {
        // The guest may already be preparing a new view when the NV2A consumes
        // this frame. Read the world shader while the matching static draw is bound.
        // Projection depth depends only on view-space W and the retail near/far values.
        const auto projection=reinterpret_cast<const float*>(xbox_GetMemoryOffset()+0x1370340);
        const double maxDepth=((s.format>>4)&15)==1 ? 65535. : 16777215.;
        if (!(projection[0]>1 && projection[5]<-1 && projection[11]==1 && projection[14]>0)) return false;
        std::array<double,4> origin{};
        for (int k=-1;k<3;++k) {
            float in[NV2A_VSH_INPUTS][4]{};
            for (int i=0;i<3;++i) in[0][i]=galleryOrigin[i];
            in[0][3]=1;
            if (k>=0) in[0][k]+=64.f;
            Nv2aVshOutput out{};
            if (!nv2a_vsh_run(in,&out)) return false;
            const double w=out.pos[3];
            const std::array<double,4> h={(2.*s.aa_sx*out.pos[0]/s.width-1)*w,
                (1-2.*s.aa_sy*out.pos[1]/s.height)*w,(1.-projection[10]/maxDepth)*w-projection[14]/maxDepth,w};
            for (int j=0;j<4;++j) {
                if (!std::isfinite(h[j])) return false;
                if (k<0) {origin[j]=h[j]; matrix[3][j]=float(h[j]);}
                else matrix[k][j]=float((h[j]-origin[j])/64.);
            }
        }
        eye=galleryOrigin;
        for (int axis:{0,1,3}) {
            float norm=0;
            for (int j=0;j<3;++j) norm+=matrix[j][axis]*matrix[j][axis];
            const float expected=axis==0 ? 2.f*s.aa_sx*projection[0]/s.width :
                                 axis==1 ? -2.f*s.aa_sy*projection[5]/s.height : 1.f;
            if (std::abs(norm-expected*expected)>.025f*expected*expected) return false;
            for (int j=0;j<3;++j) eye[j]-=matrix[3][axis]*matrix[j][axis]/norm;
        }
        return eye[0]>700 && eye[0]<1680 && eye[1]>35 && eye[1]<105 && eye[2]>700 && eye[2]<1470;
    }

    Float4 clip(float x,float y,float z) const {
        Float4 p=matrix[3];
        for (int j=0;j<4;++j)
            p[j]+=(x-galleryOrigin[0])*matrix[0][j]+(y-galleryOrigin[1])*matrix[1][j]+(z-galleryOrigin[2])*matrix[2][j];
        return p;
    }
    unsigned outside(float x,float y,float z) const {
        const auto p=clip(x,y,z);
        return unsigned(p[3]<=0) | ((p[0]<-p[3])<<1) | ((p[0]>p[3])<<2) |
               ((p[1]<-p[3])<<3) | ((p[1]>p[3])<<4);
    }
};
Camera submittedCamera;
unsigned submittedFrame=~0u,submittedSurface{};

struct MuseumUniforms {
    std::array<Float4,4> camera;
    std::array<Float4,8> portal;
    Float4 eye,ambience,crown;
};

// Clipping happens before the perspective divide, just like an ordinary world
// mesh. The two rectangles of the entrance tunnel also mask exhibits behind
// the hub walls, including when the retail portal culler removes those walls.
constexpr char galleryShader[]=R"(
cbuffer GalleryView : register(b1) { row_major float4x4 camera; float4 portal[8]; float4 eye; float4 ambience; float4 crown; };
Texture2D artwork : register(t0);
SamplerState artSampler : register(s0);
Texture2D surroundings : register(t4);
SamplerState reflectionSampler : register(s4);
struct ModelVertex { float3 pos:POSITION; uint argb:COLOR; float2 uv:TEXCOORD0; float4 normal:NORMAL; };
struct Pixel {
    float4 pos:SV_POSITION; float4 color:COLOR; float2 uv:TEXCOORD0; float3 toEye:TEXCOORD1; float3 normal:TEXCOORD2;
    float4 entry:SV_ClipDistance0; float4 exitPlane:SV_ClipDistance1;
};
Pixel vertexMain(ModelVertex v) {
    Pixel p; float4 local=float4(v.pos,1);
    p.pos=mul(local,camera); p.uv=v.uv; p.normal=v.normal.xyz;
    uint finish=v.argb>>24;
    if (eye.w==0 && (finish>=252 && finish<=254)) finish=255;
    p.color=float4((v.argb>>16)&255,(v.argb>>8)&255,v.argb&255,finish)/255.;
    p.toEye=eye.xyz-v.pos;
    [unroll] for (int i=0;i<4;++i) { p.entry[i]=dot(local,portal[i]); p.exitPlane[i]=dot(local,portal[i+4]); }
    return p;
}
float4 pixelMain(Pixel p):SV_TARGET {
    float3 albedo=artwork.Sample(artSampler,p.uv).rgb;
    float3 lit=albedo*p.color.rgb;
    if (p.color.a<.986) return float4(lit,1); // Caged lamps, material 251.
    if (p.color.a<.998) {
        bool gold=p.color.a>.994, leather=p.color.a<.990;
        float mask=gold ? smoothstep(.16,.39,albedo.r-albedo.b)*smoothstep(.10,.28,albedo.g-albedo.b)
                        : smoothstep(.12,.46,albedo.g);
        float3 n=normalize(cross(ddx(p.toEye),ddy(p.toEye)));
        float3 reflected=reflect(-normalize(p.toEye),n);
        float glint=pow(saturate(dot(reflected,normalize(float3(-.38,.76,.53)))),22);
        float strip=pow(saturate(1-abs(reflected.y-.38)*1.6),9);
        float ribbon=dot(reflected,float3(.46,.79,.40));
        float broad=exp2(-7*abs(ribbon-.2)), narrow=exp2(-33*abs(ribbon-.24));
        if (leather) {
            mask=(1-smoothstep(.23,.44,albedo.g))*(1-smoothstep(.035,.09,abs(albedo.b-albedo.r)));
            lit+=mask*(.023+.20*broad)*float3(.72,.83,1);
        } else if (gold) lit+=mask*(.055+.22*strip+.55*glint)*float3(1,.85,.45);
        else if (eye.w>1) {
            float2 uv=float2(.5+atan2(reflected.z,reflected.x)*.159154943,acos(clamp(reflected.y,-1.,1.))*.318309886);
            float3 room=surroundings.SampleLevel(reflectionSampler,uv,0).rgb;
            float3 silver=room*lerp(.87,1.15,albedo.g)+float3(.94,.97,1)*(.065+.24*narrow);
            lit=lerp(lit,silver,.76*smoothstep(.20,.55,albedo.g));
        } else lit+=smoothstep(.20,.55,albedo.g)*(.05+.40*broad+.70*narrow+.21*strip)*float3(.86,.96,1)*(1-.36*saturate(lit));
    }
    if (crown.w>0) {
        // The same pool of light falls across Ash, the brass plaque and the
        // parquet, whether the room uses baked or enhanced lighting.
        float3 offset=eye.xyz-p.toEye-crown.xyz;
        float radius=clamp(16.5-.35*offset.y,3.,16.5);
        float beam=1.-smoothstep(.53,1.22,length(offset.xz)/radius);
        float gold=smoothstep(.10,.40,albedo.r-albedo.b);
        float3 key=float3(1.,.77,.36)*beam*crown.w;
        lit=lit*(.52+.23*beam+key*.54)+key*(.053+.105*gold);
        float ceiling=smoothstep(28.,31.,offset.y);
        lit+=float3(1.,.73,.30)*ceiling*crown.w*exp2(-.07*dot(offset.xz,offset.xz));
    }
    return float4(lit,1);
}
float4 glassMain(Pixel p):SV_TARGET {
    float3 normal=normalize(cross(ddx(p.toEye),ddy(p.toEye)));
    float3 view=normalize(p.toEye);
    float grazing=1-saturate(abs(dot(normal,view)));
    float3 reflected=reflect(-view,normal);
    float overhead=smoothstep(.35,.9,reflected.y);
    // Broad highlights slide across the panes with the reflected viewing ray.
    float lightAngle=abs(dot(reflected,float3(.80,.47,-.38)));
    float highlight=1-smoothstep(.016,.095,abs(lightAngle-.26));
    return float4(p.color.rgb,p.color.a+.19*grazing*grazing*grazing+.035*overhead+.135*highlight);
}
)";
}

extern "C" void recomp_museum_graphics(void *data,unsigned bytes) {
    if (!story_museum_active() || !data || bytes<4 || memcmp(data,"FXMF",4)) return;
    auto *map=static_cast<uint8_t*>(data);
    if (bytes==0xcbec0) {
        closeMuseumSky(map);
        return;
    }
    if (bytes!=0xb7d240) return;
    const auto *gallery=collection();
    if (!gallery || bytes!=gallery->graphicsBytes) return;
    for (const auto &group:gallery->cleared) {
        if (!group.count || group.offset>bytes || group.count>(bytes-group.offset)/sizeof(Vertex)) return;
        unsigned first;
        memcpy(&first,map+group.offset,4);
        if (first!=group.firstX && first!=0) return;
    }
    for (const auto &group:gallery->cleared)
        for (unsigned i=0;i<group.count;++i) memset(map+group.offset+i*sizeof(Vertex),0,3*sizeof(float));
    museum_entry::bind(map,bytes);
    rex.bind(map,bytes);
    base.store(0x80000000u | unsigned(reinterpret_cast<uintptr_t>(data)-xbox_GetMemoryOffset()));
}

const MuseumExhibit *museum_royal_exhibit() {
    const auto *g=collection();
    if (g) for (const auto &s:g->stations) if (s.royal) return &s;
    return nullptr;
}

const MuseumExhibit *museum_exhibit(int id) {
    const auto *g=collection();
    if (!g || id<=0 || size_t(id)>g->stations.size()) return nullptr;
    const auto &s=g->stations[id-1];
    return s.royal && !achievements::costumeProgress().available.test(ASH_ROYAL) ? nullptr : &s;
}

void draw_museum_inspection(int id,uint32_t *pixels,int stride,int w,int h,float yaw,float pitch,const PreviewBackdrop *backdrop) {
    const auto *s=museum_exhibit(id);
    if (!s) return;
    const auto *g=collection();
    const auto &art=!recomp_enhanced_art() && !g->standardAtlas.empty() ? g->standardAtlas : g->atlas;
    raster_museum_object(g->meshes[id-1],*s,art,g->side,g->levels,pixels,stride,w,h,yaw,pitch,backdrop);
}

int museum_aimed_exhibit(const float *eye,const float *target) {
    const auto *g=collection();
    if (!g || !museum_gallery_walking(eye[0],eye[2],eye[1]-12.f)) return 0;
    float dx=target[0]-eye[0],dy=target[1]-eye[1],dz=target[2]-eye[2];
    const float len=std::sqrt(dx*dx+dy*dy+dz*dz);
    if (!(len>.001f)) return 0;
    dx/=len;dy/=len;dz/=len;
    int chosen=0;
    float nearest=22.f;
    for (size_t i=0;i<g->stations.size();++i) {
        const auto &s=g->stations[i];
        if (s.royal && !achievements::costumeProgress().available.test(ASH_ROYAL)) continue;
        float x=eye[0]-s.x,z=eye[2]-s.z;
        // A visitor can inspect from any aisle, including the end of a bench.
        float front=x*s.nx+z*s.nz, side=z*s.nx-x*s.nz;
        if (std::abs(front)>s.halfDepth+nearest || std::abs(side)>s.halfWidth+nearest) continue;
        float facing=dx*s.nx+dz*s.nz;
        const float origin[]={side,eye[1]-s.floor,front};
        const float direction[]={dz*s.nx-dx*s.nz,dy,facing};
        const float low[]={-s.halfWidth,0,-s.halfDepth}, high[]={s.halfWidth,s.height+.7f,s.halfDepth+.6f};
        float enter=0,leave=nearest;
        for(int k=0;k<3 && leave>=enter;++k) {
            if (std::abs(direction[k])<.00001f) {
                if (origin[k]<low[k] || origin[k]>high[k]) leave=-1;
            } else {
                float a=(low[k]-origin[k])/direction[k], b=(high[k]-origin[k])/direction[k];
                enter=std::max(enter,std::min(a,b));leave=std::min(leave,std::max(a,b));
            }
        }
        if (enter<=leave && enter<nearest) {nearest=enter;chosen=int(i)+1;}
    }
    return chosen;
}

namespace {
float segmentDistance(float x,float z,const Point2 &a,const Point2 &b) {
    const float dx=b[0]-a[0],dz=b[1]-a[1];
    const float t=std::max(0.f,std::min(1.f,((x-a[0])*dx+(z-a[1])*dz)/(dx*dx+dz*dz)));
    return std::hypot(x-a[0]-t*dx,z-a[1]-t*dz);
}
bool insideRoom(const std::vector<Point2> &room,float x,float z,size_t first=0) {
    bool inside=false;
    for(size_t i=first,j=room.size()-1;i<room.size();j=i++) {
        const auto &a=room[i], &b=room[j];
        if ((a[1]>z)!=(b[1]>z) && x<(b[0]-a[0])*(z-a[1])/(b[1]-a[1])+a[0]) inside=!inside;
    }
    return inside;
}
}

bool museum_has_bestiary() {
    const auto *g=collection();
    return g && g->rooms.size()>=3;
}

bool museum_has_npcs() {
    const auto *g=collection();
    return g && g->rooms.size()==maxWings;
}

bool museum_gallery_walking(float x,float z,float floor) {
    const auto *g=collection();
    if (!g) return false;
    for (size_t i=0;i<g->rooms.size();++i) {
        if (std::abs(g->meshes[2*(g->stations.size()+i)].low[1]-floor)>6.f) continue;
        const auto &room=g->rooms[i];
        if (insideRoom(room,x,z) || segmentDistance(x,z,room[0],room[1])<7.f) return true;
    }
    return false;
}

bool museum_gallery_passable(float x,float z,float floor) {
    const auto *g=collection();
    if (!g) return true;
    // The eye sits on the visitor's centreline. Leave room for the camera's
    // near plane when turning against a wall, its picture frames and the jambs.
    constexpr float wallClearance=5.75f;
    for (size_t wing=0;wing<g->rooms.size();++wing) {
        if (std::abs(g->meshes[2*(g->stations.size()+wing)].low[1]-floor)>6.f) continue;
        const auto &room=g->rooms[wing];
        for (size_t i=1;i<room.size();++i) {
            // The upper opening is straight and has no frames beside its jambs.
            const bool jamb=floor>81.f && (i<=2 || i+2>=room.size());
            const float clearance=jamb ? 3.4f : wallClearance;
            if (segmentDistance(x,z,room[i],room[(i+1)%room.size()])<clearance) return false;
        }
    }
    constexpr float standClearance=2.65f;
    for (const auto &s:g->stations) {
        if (std::abs(s.floor-floor)>6.f) continue;
        const float dx=x-s.x,dz=z-s.z;
        const float a=std::max(0.f,std::abs(dx*s.nx+dz*s.nz)-s.halfDepth);
        const float b=std::max(0.f,std::abs(dz*s.nx-dx*s.nz)-s.halfWidth);
        if (a*a+b*b<standClearance*standClearance) return false;
    }
    return true;
}

// EDMap3's moon is a camera-facing disc. Move its pivot and both culling
// boxes with the vertices, once the tour's scene instances have loaded.
// The ray from the entrance (1176,60,1332) passes through the central pane.
void museum_position_moon() {
    const unsigned graphics=base.load();
    if (!graphics || !story_museum_active()) return;
    const auto mem=xbox_GetMemoryOffset();
    auto *map=reinterpret_cast<uint8_t*>(mem+graphics);
    if (memcmp(map,"FXMF",4)) return;
    auto *disc=reinterpret_cast<Vertex*>(map+0x127774);
    const Vertex center=disc[1];
    if (std::abs(center.z-1710.869f)>.01f || std::abs(center.y-448.239f)>.01f) return;

    auto word=[mem](unsigned address) {
        unsigned result;
        memcpy(&result,reinterpret_cast<const void*>(mem+address),sizeof result);
        return result;
    };
    constexpr unsigned moonInstance=158, vertexCount=25;
    const unsigned instances=word(0x163e6b4);
    if (!instances || instances>0x3ff0000) return;
    const unsigned mesh=word(instances+moonInstance*84+0x44);
    if (!mesh || mesh>0x3ffff00) return;
    const unsigned group=word(mesh);
    if (!group || group>0x3ffff00 || word(group+4)!=vertexCount) return;

    // Packed XMF records are not always aligned. Each has min, max and pivot.
    using Bounds=std::array<float,9>;
    Bounds bounds;
    auto *objectBox=reinterpret_cast<void*>(mem+mesh+36);
    auto *partBox=reinterpret_cast<void*>(mem+group+28);
    memcpy(bounds.data(),objectBox,sizeof bounds);
    if (std::abs(bounds[8]-center.z)>.01f || memcmp(partBox,bounds.data(),sizeof bounds)) return;
    const float dy=560.f-center.y, dz=794.5f-center.z;
    for (unsigned i=0;i<vertexCount;++i) {
        disc[i].y+=dy;
        disc[i].z+=dz;
    }
    for (unsigned i=0;i<bounds.size();i+=3) {
        bounds[i+1]+=dy;
        bounds[i+2]+=dz;
    }
    memcpy(objectBox,bounds.data(),sizeof bounds);
    memcpy(partBox,bounds.data(),sizeof bounds);
}

bool museum_world_visible() {
    if (!story_museum_active() || !base.load()) return false;
    const auto mem=xbox_GetMemoryOffset();
    auto flag=[mem](unsigned address) { return *reinterpret_cast<const unsigned*>(mem+address); };
    return flag(0x160f64)==3 && flag(0x16d5d0)==1 && !flag(0x163d21c) &&
           !flag(0x1609e20) && !flag(0x16379ac);
}

void museum_tick_rex(float dt,bool inLobby,const float *eye,const float *target) {
    if (!museum_world_visible()) return;
    auto *map=reinterpret_cast<uint8_t*>(xbox_GetMemoryOffset()+base.load());
    if (!memcmp(map,"FXMF",4)) rex.tick(map,dt,inLobby,eye,target);
}

void museum_capture_world_camera(const Nv2aSurface &s,const Nv2aBatch &b,unsigned frame) {
    if ((submittedFrame==frame && submittedSurface==s.color_va) || !b.texture ||
        !b.state->depth_test_enable || !b.state->depth_write || !b.count || b.vertices[0].rhw==1.f) return;
    const Gallery *g=collection();
    const unsigned texture=b.texture->offset, map=base.load();
    if (!g || texture<map || !std::binary_search(g->anchors.begin(),g->anchors.end(),texture-map)) return;
    Camera camera;
    if (camera.readSubmitted(s)) {
        submittedCamera=camera; submittedFrame=frame; submittedSurface=s.color_va;
    }
}

namespace {
using Microsoft::WRL::ComPtr;
struct IndexRange { UINT first{},count{}; };
struct WingRanges { IndexRange interior,door,glass,casters; };

constexpr unsigned fixtureColumns=6, fixtureRows=4, shadowTile=256;
struct Spot { Float4 origin, forward, across, up; };
constexpr unsigned lightTiles=16, lightSlices=4;
struct LightUniforms {
    std::array<Spot,64> lamps{};
    std::array<std::array<uint32_t,4>,lightTiles*lightTiles*lightSlices/2> masks{};
    Float4 grid{},room{},tileXZ{};
    unsigned columns=fixtureColumns,rows=fixtureRows,shadowColumns{},shadowCount{};
};
static_assert(sizeof(Spot)==64 && sizeof(LightUniforms)==12352);

// Geometry and light positions share the gallery's camera-relative origin.
// Every beam starts at a real fitting. Cases and prints can share a diffuser.
bool layOutLights(const Gallery &g,size_t wing,LightUniforms &rig) {
    const auto &plan=g.rooms[wing];
    if (plan.size()!=9) return false;
    const auto &shell=g.meshes[2*g.stations.size()+2*wing];
    const float left=shell.low[0]-galleryOrigin[0],right=shell.high[0]-galleryOrigin[0];
    const float nearZ=shell.low[2]-galleryOrigin[2],farZ=shell.high[2]-galleryOrigin[2];
    const float floor=shell.low[1]-galleryOrigin[1],ceiling=shell.high[1]-galleryOrigin[1];
    const float dx=(right-left)/(fixtureColumns+.55f),dz=(farZ-nearZ)/(fixtureRows+.8f);
    rig.grid={(left+right-(fixtureColumns-1)*dx)*.5f,(nearZ+farZ-(fixtureRows-1)*dz)*.5f,dx,dz};
    if (right<=left || farZ<=nearZ || ceiling<=floor) return false;
    const float hx=(right-left)/(2*lightTiles),hz=(farZ-nearZ)/(2*lightTiles),hy=(ceiling-floor)/(2*lightSlices);
    const float radius=std::sqrt(hx*hx+hy*hy+hz*hz)+.03f;
    rig.tileXZ={left,nearZ,.5f/hx,.5f/hz};
    std::array<bool,fixtureColumns*fixtureRows> used{};
    unsigned count=0;
    enum Kind { display, painting, aisle };
    auto aim=[&](float x,float y,float z,float nx,float nz,Kind kind) {
        if (count==rig.lamps.size()) return false;
        unsigned chosen=0;
        float best=1.e30f;
        for (unsigned i=0;i<used.size();++i) {
            const float ox=rig.grid[0]+(i%fixtureColumns)*dx-x,oz=rig.grid[1]+(i/fixtureColumns)*dz-z;
            const float setback=kind==aisle ? 0.f : 15.f;
            const float a=ox-setback*nx,b=oz-setback*nz;
            const float behind=kind==display ? std::max(0.f,7.f-ox*nx-oz*nz) : 0.f;
            const float score=a*a+b*b+4*behind*behind;
            if (score<best) { best=score;chosen=i; }
        }
        used[chosen]=true;
        const float lx=rig.grid[0]+(chosen%fixtureColumns)*dx,lz=rig.grid[1]+(chosen/fixtureColumns)*dz;
        const float fx=x-lx,fy=y-(ceiling-.32f),fz=z-lz;
        const float horizontal=std::hypot(fx,fz),len=std::hypot(horizontal,fy);
        const float sx=horizontal>.001f ? fz/horizontal : 1.f,sz=horizontal>.001f ? -fx/horizontal : 0.f;
        const float reach=kind==display ? 75.f : kind==painting ? 62.f : 55.f;
        auto &l=rig.lamps[count];
        l.origin={lx,ceiling-.32f,lz,reach}; l.forward={fx/len,fy/len,fz/len,float(kind)};
        const float outer=wing==2 ? (kind==aisle ? .79f : kind==display ? .835f : .78f)
                                  : (kind==aisle ? .61f : kind==display ? .75f : .66f);
        l.across={sx,0,sz,outer}; l.up={sz*l.forward[1],horizontal/len,-sx*l.forward[1],0};
        // Precompute conservative light lists once per wing. A cell's bounding
        // sphere must intersect both the beam and its range to need a pixel test.
        const float sine=std::sqrt(1.f-outer*outer);
        for (unsigned i=0;i<lightTiles*lightTiles*lightSlices;++i) {
            const float ax=left+(2*(i%lightTiles)+1)*hx-lx;
            const float az=nearZ+(2*(i/lightTiles%lightTiles)+1)*hz-lz;
            const float ay=floor+(2*(i/(lightTiles*lightTiles))+1)*hy-l.origin[1];
            const float d2=ax*ax+ay*ay+az*az;
            if (d2>(reach+radius)*(reach+radius)) continue;
            const float axial=ax*l.forward[0]+ay*l.forward[1]+az*l.forward[2];
            const float side=std::sqrt(std::max(0.f,d2-axial*axial));
            if (side*outer-axial*sine>radius) continue;
            rig.masks[i/2][2*(i%2)+count/32]|=uint32_t(1)<<(count%32);
        }
        ++count;
        return true;
    };
    for (const auto &s:g.stations) if (insideRoom(plan,s.x,s.z))
        if (!aim(s.x-galleryOrigin[0],s.floor-galleryOrigin[1]+.62f*s.height,s.z-galleryOrigin[2],s.nx,s.nz,display))
            return false;
    if (!count) return false;
    rig.shadowCount=count;
    rig.shadowColumns=count<=16 ? 4u : 8u;
    const unsigned shadowRows=(count+rig.shadowColumns-1)/rig.shadowColumns;
    rig.room={floor,ceiling,1.f/rig.shadowColumns,1.f/shadowRows};
    // These are the four picture walls in the gallery bank's perimeter order.
    constexpr int prints[maxWings][4]={{3,5,3,5},{3,5,3,5},{3,4,3,3},{6,5,6,4}};
    const auto &printCounts=prints[wing];
    for (unsigned wall=0;wall<4;++wall) {
        const auto &a=plan[3+wall],&b=plan[4+wall];
        const float x=b[0]-a[0],z=b[1]-a[1],length=std::hypot(x,z);
        if (length<1.f) return false;
        float nx=-z/length,nz=x/length;
        if (nx*(shell.low[0]+shell.high[0]-a[0]-b[0])+nz*(shell.low[2]+shell.high[2]-a[1]-b[1])<0) {
            nx=-nx;nz=-nz;
        }
        for (int i=0;i<printCounts[wall];++i) {
            const float t=(i+.5f)/printCounts[wall];
            if (!aim(a[0]+t*x-galleryOrigin[0],floor+19.2f,a[1]+t*z-galleryOrigin[2],nx,nz,painting)) return false;
        }
    }
    for (unsigned i=0;i<used.size();++i) if (!used[i])
        if (!aim(rig.grid[0]+(i%fixtureColumns)*dx,floor,rig.grid[1]+(i/fixtureColumns)*dz,0,0,aisle)) return false;
    return true;
}

struct GalleryLights {
    struct Wing { ComPtr<ID3D11Buffer> rig; ComPtr<ID3D11ShaderResourceView> shadows; };
    std::array<Wing,maxWings> wings;
    ComPtr<ID3D11PixelShader> opaque,glass;
    ComPtr<ID3D11SamplerState> sampler;
    bool attempted=false;

    bool prepare(ID3D11Device *device,const Gallery &g,ID3D11InputLayout *layout,ID3D11Buffer *vertices,
                 ID3D11Buffer *indices,const std::array<WingRanges,maxWings> &ranges) {
        attempted=true;
        const std::string source=std::string(galleryShader)+museumLightingShader;
        auto compile=[&](const char *entry,const char *profile,ComPtr<ID3DBlob> &blob) {
            ComPtr<ID3DBlob> error;
            HRESULT hr=D3DCompile(source.data(),source.size(),"museum lighting",nullptr,nullptr,entry,profile,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error);
            if (FAILED(hr) && error) fprintf(stderr,"[MUSEUM] %s\n",static_cast<const char*>(error->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        ComPtr<ID3DBlob> vs,ps,gs;
        ComPtr<ID3D11VertexShader> shadowVS;
        if (!compile("shadowMain","vs_5_0",vs) || !compile("museumLightMain","ps_5_0",ps) ||
            !compile("museumGlassMain","ps_5_0",gs) ||
            FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&shadowVS)) ||
            FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&opaque)) ||
            FAILED(device->CreatePixelShader(gs->GetBufferPointer(),gs->GetBufferSize(),nullptr,&glass))) return false;

        CD3D11_SAMPLER_DESC ss(D3D11_DEFAULT);
        ss.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;ss.ComparisonFunc=D3D11_COMPARISON_LESS_EQUAL;
        CD3D11_RASTERIZER_DESC rs(D3D11_DEFAULT);rs.CullMode=D3D11_CULL_NONE;
        ComPtr<ID3D11RasterizerState> raster;
        ComPtr<ID3D11DeviceContext> bake;
        ComPtr<ID3D11Buffer> shadowCamera;
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(Spot);cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateSamplerState(&ss,&sampler)) ||
            FAILED(device->CreateRasterizerState(&rs,&raster)) || FAILED(device->CreateDeferredContext(0,&bake)) ||
            FAILED(device->CreateBuffer(&cb,nullptr,&shadowCamera))) return false;
        UINT stride=sizeof(RenderVertex),offset=0;
        bake->IASetInputLayout(layout);bake->IASetVertexBuffers(0,1,&vertices,&stride,&offset);
        bake->IASetIndexBuffer(indices,DXGI_FORMAT_R32_UINT,0);
        bake->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        bake->VSSetShader(shadowVS.Get(),nullptr,0);bake->VSSetConstantBuffers(0,1,shadowCamera.GetAddressOf());
        bake->RSSetState(raster.Get());
        std::array<Wing,maxWings> prepared;
        for (size_t wing=0;wing<g.rooms.size();++wing) {
            LightUniforms rig{};
            if (!layOutLights(g,wing,rig)) return false;
            cb.ByteWidth=sizeof rig; cb.Usage=D3D11_USAGE_IMMUTABLE;
            D3D11_SUBRESOURCE_DATA data{&rig,0,0};
            if (FAILED(device->CreateBuffer(&cb,&data,&prepared[wing].rig))) return false;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width=shadowTile*rig.shadowColumns;
            desc.Height=shadowTile*((rig.shadowCount+rig.shadowColumns-1)/rig.shadowColumns);
            desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R32_TYPELESS;
            desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_DEPTH_STENCIL;
            D3D11_DEPTH_STENCIL_VIEW_DESC ds{};ds.Format=DXGI_FORMAT_D32_FLOAT;ds.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
            D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32_FLOAT;sv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
            sv.Texture2D.MipLevels=1;
            ComPtr<ID3D11Texture2D> atlas;
            ComPtr<ID3D11DepthStencilView> depth;
            if (FAILED(device->CreateTexture2D(&desc,nullptr,&atlas)) || FAILED(device->CreateDepthStencilView(atlas.Get(),&ds,&depth)) ||
                FAILED(device->CreateShaderResourceView(atlas.Get(),&sv,&prepared[wing].shadows))) return false;
            bake->OMSetRenderTargets(0,nullptr,depth.Get());
            bake->ClearDepthStencilView(depth.Get(),D3D11_CLEAR_DEPTH,1,0);
            const auto &casters=ranges[wing].casters;
            for (unsigned i=0;i<rig.shadowCount;++i) {
                D3D11_VIEWPORT vp={float(i%rig.shadowColumns*shadowTile),float(i/rig.shadowColumns*shadowTile),
                                   float(shadowTile),float(shadowTile),0.f,1.f};
                bake->RSSetViewports(1,&vp);bake->UpdateSubresource(shadowCamera.Get(),0,nullptr,&rig.lamps[i],0,0);
                bake->DrawIndexed(casters.count,casters.first,0);
            }
        }
        ComPtr<ID3D11CommandList> commands;
        if (FAILED(bake->FinishCommandList(FALSE,&commands))) return false;
        ComPtr<ID3D11DeviceContext> immediate;
        device->GetImmediateContext(&immediate);
        immediate->ExecuteCommandList(commands.Get(),TRUE);
        wings=std::move(prepared);
        return true;
    }
    void bind(ID3D11DeviceContext *ctx,size_t wing,ID3D11Buffer *view,bool panes) {
        ctx->PSSetShader(panes ? glass.Get() : opaque.Get(),nullptr,0);
        ID3D11Buffer *buffers[]={view,wings[wing].rig.Get()};
        ctx->PSSetConstantBuffers(1,2,buffers);
        ctx->PSSetShaderResources(1,1,wings[wing].shadows.GetAddressOf());
        ctx->PSSetSamplers(1,1,sampler.GetAddressOf());
    }
};
struct GalleryGpu {
    bool crowned=false;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11PixelShader> pixelShader,glassShader;
    ComPtr<ID3D11BlendState> glassBlend;
    ComPtr<ID3D11DepthStencilState> glassDepth;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices,indices,uniforms;
    ComPtr<ID3D11ShaderResourceView> atlas, standardAtlas;
    std::array<WingRanges,maxWings> ranges{};
    GalleryLights lights;

    bool prepare(ID3D11Device *device,const Gallery &g) {
        auto compile=[](const char *entry,const char *profile,ComPtr<ID3DBlob> &blob) {
            ComPtr<ID3DBlob> error;
            const HRESULT hr=D3DCompile(galleryShader,sizeof galleryShader-1,"museum",nullptr,nullptr,entry,profile,
                                        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error);
            if (FAILED(hr) && error) fprintf(stderr,"[MUSEUM] %s\n",static_cast<const char*>(error->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        ComPtr<ID3DBlob> vs,ps,glass;
        if (!compile("vertexMain","vs_5_0",vs) || !compile("pixelMain","ps_5_0",ps) ||
            !compile("glassMain","ps_5_0",glass)) return false;
        const D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,x),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32_UINT,0,offsetof(Vertex,color),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,u),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_SNORM,0,offsetof(RenderVertex,normal),D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if (FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertexShader)) ||
            FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixelShader)) ||
            FAILED(device->CreatePixelShader(glass->GetBufferPointer(),glass->GetBufferSize(),nullptr,&glassShader)) ||
            FAILED(device->CreateInputLayout(elements,4,vs->GetBufferPointer(),vs->GetBufferSize(),&layout))) return false;

        D3D11_BLEND_DESC blend{};
        auto &target=blend.RenderTarget[0];
        target.BlendEnable=TRUE;
        target.SrcBlend=D3D11_BLEND_SRC_ALPHA; target.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
        target.SrcBlendAlpha=D3D11_BLEND_ONE; target.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
        target.BlendOp=target.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        target.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        CD3D11_DEPTH_STENCIL_DESC depth(D3D11_DEFAULT);
        depth.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        if (FAILED(device->CreateBlendState(&blend,&glassBlend)) ||
            FAILED(device->CreateDepthStencilState(&depth,&glassDepth))) return false;

        std::vector<RenderVertex> verts;
        std::vector<uint32_t> ids,paneIds;
        auto append=[&](const MuseumMesh &mesh,bool stand=false,const uint32_t *normals=nullptr) {
            const uint32_t first=uint32_t(verts.size());
            for (auto v:mesh.vertices) {
                v.x-=galleryOrigin[0]; v.y-=galleryOrigin[1]; v.z-=galleryOrigin[2];
                verts.push_back({v,normals ? *normals++ : 0u});
            }
            if (!stand) {
                for (uint16_t i:mesh.indices) ids.push_back(first+i);
                return;
            }
            for (size_t t=0;t<mesh.indices.size();t+=3) {
                auto &batch=(mesh.vertices[mesh.indices[t]].color>>24)<255 ? paneIds : ids;
                for (size_t k=t;k<t+3;++k) batch.push_back(first+mesh.indices[k]);
            }
        };
        const size_t count=g.stations.size();
        for (size_t wing=0;wing<g.rooms.size();++wing) {
            const size_t shell=2*count+2*wing;
            auto &interior=ranges[wing].interior;
            interior.first=UINT(ids.size());
            auto &casters=ranges[wing].casters;
            casters.first=UINT(ids.size());
            for (size_t i=0;i<count;++i) {
                const auto &s=g.stations[i];
                if (insideRoom(g.rooms[wing],s.x,s.z)) {
                    append(g.meshes[count+i],true);
                    if (s.royal && !crowned) continue;
                    const auto &n=g.modelNormals[i];
                    append(g.meshes[i],false,n.empty() ? nullptr : n.data());
                }
            }
            casters.count=UINT(ids.size())-casters.first;
            // Opaque exhibits can reject hidden wall and floor pixels early.
            append(g.meshes[shell]);
            interior.count=UINT(ids.size())-interior.first;
            auto &door=ranges[wing].door;
            door.first=UINT(ids.size()); append(g.meshes[shell+1]); door.count=UINT(ids.size())-door.first;
            ranges[wing].glass={UINT(ids.size()),UINT(paneIds.size())};
            ids.insert(ids.end(),paneIds.begin(),paneIds.end());
            paneIds.clear();
        }
        auto buffer=[&](UINT bind,UINT bytes,const void *data,ID3D11Buffer **out) {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth=bytes; desc.BindFlags=bind; desc.Usage=data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
            D3D11_SUBRESOURCE_DATA initial{data,0,0};
            return SUCCEEDED(device->CreateBuffer(&desc,data ? &initial : nullptr,out));
        };
        if (!buffer(D3D11_BIND_VERTEX_BUFFER,UINT(verts.size()*sizeof(RenderVertex)),verts.data(),&vertices) ||
            !buffer(D3D11_BIND_INDEX_BUFFER,UINT(ids.size()*sizeof(uint32_t)),ids.data(),&indices) ||
            !buffer(D3D11_BIND_CONSTANT_BUFFER,sizeof(MuseumUniforms),nullptr,&uniforms)) return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=g.side;d.ArraySize=d.SampleDesc.Count=1;d.MipLevels=g.levels;
        d.Format=DXGI_FORMAT_BC1_UNORM;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        auto upload=[&](const std::vector<uint8_t> &art,ComPtr<ID3D11ShaderResourceView> &view){
            D3D11_SUBRESOURCE_DATA mips[8]{};
            size_t bytes=0;
            for (unsigned m=0;m<g.levels;++m) {
                const unsigned side=g.side>>m;
                mips[m]={art.data()+bytes,side*2,0}; bytes+=side*side/2;
            }
            ComPtr<ID3D11Texture2D> texture;
            return SUCCEEDED(device->CreateTexture2D(&d,mips,&texture)) &&
                   SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
        };
        return upload(g.atlas,atlas) && (g.standardAtlas.empty() || upload(g.standardAtlas,standardAtlas));
    }
};

bool visibleBounds(const Camera &camera,const MuseumMesh &mesh) {
    unsigned outside=31;
    for (int k=0;k<8 && outside;++k)
        outside&=camera.outside(k&1 ? mesh.high[0] : mesh.low[0],k&2 ? mesh.high[1] : mesh.low[1],
                                k&4 ? mesh.high[2] : mesh.low[2]);
    return outside==0;
}

bool interiorVisible(const Camera &camera,const std::vector<Point2> &room,float floor,MuseumUniforms &uniforms) {
    // Vertices 2 through the end outline the room itself. A visitor inside it
    // can see the whole interior, including the walls beside the angled opening.
    if (insideRoom(room,camera.eye[0],camera.eye[2],2)) return true;
    // The first edge in the collision outline faces the hub. The second edge
    // runs along a jamb to the inner opening. Use the same authored dimensions.
    auto direction=[](const Point2 &a,const Point2 &b) -> Point2 {
        const float dx=b[0]-a[0],dz=b[1]-a[1],length=std::hypot(dx,dz);
        return {dx/length,dz/length};
    };
    const Point2 across=direction(room[0],room[1]),inward=direction(room[1],room[2]);
    const float travel=std::hypot(room[2][0]-room[1][0],room[2][1]-room[1][1]);
    constexpr float halfWidth=16.38f,height=23.36f; // Slightly inside the surrounding timber.
    for (int opening=0;opening<2;++opening) {
        const float along=opening ? travel : .40f;
        const float x=(room[0][0]+room[1][0])*.5f+inward[0]*along;
        const float z=(room[0][1]+room[1][1])*.5f+inward[1]*along;
        const float dx=camera.eye[0]-x,dz=camera.eye[2]-z;
        const float forward=-(dx*inward[0]+dz*inward[1]);
        if (forward<=.02f) {
            if (opening && !insideRoom(room,camera.eye[0],camera.eye[2])) return false;
            continue;
        }
        unsigned outside=31;
        for (int k=0;k<4;++k) {
            const float u=k&1 ? halfWidth : -halfWidth;
            outside&=camera.outside(x+across[0]*u,floor+(k&2 ? height : 0),z+across[1]*u);
        }
        if (outside) return false;
        const float u=dx*across[0]+dz*across[1],h=camera.eye[1]-floor;
        auto plane=[&](float side,float up,float depth,float constant) -> Float4 {
            const float nx=side*across[0]+depth*inward[0],nz=side*across[1]+depth*inward[1];
            return {nx,up,nz,constant+nx*(galleryOrigin[0]-x)+up*(galleryOrigin[1]-floor)+nz*(galleryOrigin[2]-z)};
        };
        Float4 *p=uniforms.portal.data()+4*opening;
        p[0]=plane(forward,0,halfWidth+u,forward*halfWidth);
        p[1]=plane(-forward,0,halfWidth-u,forward*halfWidth);
        p[2]=plane(0,forward,h,0);
        p[3]=plane(0,-forward,height-h,forward*height);
    }
    return true;
}
}

void draw_museum_gallery(ID3D11Device *device,ID3D11DeviceContext *ctx,const Nv2aSurface &surface,unsigned frame,bool hasReflectionProbe) {
    const Gallery *g=collection();
    if (!g) return;
    Camera live;
    if (!live.read(surface)) return;
    const bool hasSubmission=submittedFrame==frame && submittedSurface==surface.color_va;
    static Camera previousLive;
    static unsigned previousFrame=~0u;
    static bool queuedView=false;
    const bool consecutive=previousFrame!=~0u && frame-previousFrame==1;
    if (!consecutive) queuedView=false;
    if (consecutive && hasSubmission) {
        auto difference=[](const Camera &a,const Camera &b) {
            float sum=0;
            for (int i=0;i<3;++i) {
                const float displacement=a.eye[i]-b.eye[i];
                const float turn=64*(a.matrix[i][3]-b.matrix[i][3]);
                sum+=displacement*displacement+turn*turn;
            }
            return sum;
        };
        // Keep the same camera cadence when turning from the native doorframe
        // toward a gallery wall. At rest the two matrices are indistinguishable.
        if (difference(previousLive,live)>.0025f)
            queuedView=difference(previousLive,submittedCamera)<difference(live,submittedCamera);
    }
    const Camera camera=hasSubmission ? submittedCamera : queuedView ? previousLive : live;
    previousLive=live; previousFrame=frame;
    static const bool viewTrace=std::getenv("RECOMP_MUSEUM_VIEW_TRACE")!=nullptr;
    if (viewTrace) {
        float angle=0;
        for (int j=0;j<3;++j) angle+=live.matrix[j][3]*camera.matrix[j][3];
        fprintf(stderr,"[MUSEUM VIEW] %u %s %.3f %.3f eye %.5f %.5f %.5f rightY %.7f upY %.7f lookY %.7f\n",
                frame,hasSubmission ? "world" : "room",std::acos(std::max(-1.f,std::min(1.f,angle)))*57.29578f,
                std::hypot(live.eye[0]-camera.eye[0],live.eye[2]-camera.eye[2]),
                camera.eye[0],camera.eye[1],camera.eye[2],camera.matrix[1][0],camera.matrix[1][1],camera.matrix[1][3]);
    }
    static GalleryGpu gpu;
    const bool crowned=achievements::costumeProgress().available.test(ASH_ROYAL);
    if (!gpu.atlas || gpu.crowned!=crowned) {
        GalleryGpu next;
        next.crowned=crowned;
        if (!next.prepare(device,*g)) return;
        gpu=std::move(next);
    }
    const UINT stride=sizeof(RenderVertex),offset=0;
    ctx->IASetInputLayout(gpu.layout.Get());
    ctx->IASetVertexBuffers(0,1,gpu.vertices.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(gpu.indices.Get(),DXGI_FORMAT_R32_UINT,0);
    ctx->VSSetShader(gpu.vertexShader.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,gpu.uniforms.GetAddressOf());
    ctx->PSSetShader(gpu.pixelShader.Get(),nullptr,0);
    auto &art=!recomp_enhanced_art() && gpu.standardAtlas ? gpu.standardAtlas : gpu.atlas;
    ctx->PSSetShaderResources(0,1,art.GetAddressOf());
    MuseumUniforms unrestricted{camera.matrix,{}};
    for (int i=0;i<3;++i) unrestricted.eye[i]=camera.eye[i]-galleryOrigin[i];
    unrestricted.eye[3]=hasReflectionProbe ? 2.f : float(recomp_debug_reflections()!=0);
    unrestricted.portal.fill({0,0,0,1});
    const float reveal=crowned ? museum_reveal_light() : 0.f;
    if (reveal>0) {
        if (const auto *stand=museum_royal_exhibit())
            unrestricted.crown={stand->x-galleryOrigin[0],stand->floor-galleryOrigin[1],stand->z-galleryOrigin[2],reveal};
    }
    const size_t architecture=2*g->stations.size();
    std::array<MuseumUniforms,maxWings> wingViews;
    wingViews.fill(unrestricted);
    std::array<bool,maxWings> showGlass{};
    auto &lights=gpu.lights;
    const bool enhanced=recomp_enhanced_lighting()!=0;
    if (enhanced && !lights.attempted &&
        !lights.prepare(device,*g,gpu.layout.Get(),gpu.vertices.Get(),gpu.indices.Get(),gpu.ranges))
        fprintf(stderr,"[MUSEUM] Enhanced lighting unavailable; using original room materials.\n");
    const bool relight=enhanced && lights.wings[0].rig;
    ComPtr<ID3D11Buffer> formerView,formerRig;
    ComPtr<ID3D11ShaderResourceView> formerShadow;
    ComPtr<ID3D11SamplerState> formerSampler;
    if (relight) {
        ctx->PSGetConstantBuffers(1,1,&formerView);ctx->PSGetConstantBuffers(2,1,&formerRig);
        ctx->PSGetShaderResources(1,1,&formerShadow);ctx->PSGetSamplers(1,1,&formerSampler);
    }
    if (!relight) ctx->PSGetConstantBuffers(1,1,&formerView);
    ctx->PSSetConstantBuffers(1,1,gpu.uniforms.GetAddressOf());
    auto submit=[&](const MuseumUniforms &u,const IndexRange &r) {
        ctx->UpdateSubresource(gpu.uniforms.Get(),0,nullptr,&u,0,0);
        ctx->DrawIndexed(r.count,r.first,0);
    };
    for (size_t wing=0;wing<g->rooms.size();++wing) {
        const auto &shell=g->meshes[architecture+2*wing];
        const auto &door=g->meshes[architecture+2*wing+1];
        const auto &ranges=gpu.ranges[wing];
        if (visibleBounds(camera,door)) submit(unrestricted,ranges.door);
        auto &clipped=wingViews[wing];
        if (visibleBounds(camera,shell) && interiorVisible(camera,g->rooms[wing],shell.low[1],clipped)) {
            if (wing==2 && relight) {
                // A single failing fitting eases down and recovers. Its lens and
                // every spotlight attached to it share the same brightness.
                const double t=double(GetTickCount64())*.001;
                const float dip=float(std::max(0.,std::sin(.91*t)+.28*std::sin(1.43*t)-.54));
                clipped.ambience={1.f,1.f-dip*float(.71+.23*std::cos(6.2*t)),4.f,2.f};
            }
            if (relight) lights.bind(ctx,wing,gpu.uniforms.Get(),false);
            submit(clipped,ranges.interior);
            if (relight) ctx->PSSetShader(gpu.pixelShader.Get(),nullptr,0);
            showGlass[wing]=ranges.glass.count!=0;
        }
    }
    if (std::any_of(showGlass.begin(),showGlass.end(),[](bool visible){return visible;})) {
        ComPtr<ID3D11BlendState> previousBlend;
        ComPtr<ID3D11DepthStencilState> previousDepth;
        FLOAT blendFactor[4];
        UINT sampleMask,stencilRef;
        ctx->OMGetBlendState(&previousBlend,blendFactor,&sampleMask);
        ctx->OMGetDepthStencilState(&previousDepth,&stencilRef);
        ctx->OMSetBlendState(gpu.glassBlend.Get(),nullptr,sampleMask);
        ctx->OMSetDepthStencilState(gpu.glassDepth.Get(),0);
        ctx->PSSetShader(gpu.glassShader.Get(),nullptr,0);
        for (size_t wing=0;wing<showGlass.size();++wing) if (showGlass[wing]) {
            if (relight) lights.bind(ctx,wing,gpu.uniforms.Get(),true);
            submit(wingViews[wing],gpu.ranges[wing].glass);
        }
        if (showGlass[0] && insideRoom(g->rooms[0],camera.eye[0],camera.eye[2])) {
            for (size_t i=0;i<g->stations.size();++i) {
                const auto &s=g->stations[i];
                if (s.title!=L"Electric Sword" || !visibleBounds(camera,g->meshes[i])) continue;
                const auto blade=museum_sword_blade(s);
                auto project=[&](const lightning::Point &v) {
                    auto p=camera.clip(v[0],v[1],v[2]);
                    // Lift the filaments just off the steel, behind the glass.
                    p[2]-=(p[3]-p[2])*.25f/std::max(1.f,p[3]-.25f);
                    return p;
                };
                D3D11_VIEWPORT vp{};
                UINT count=1;
                ctx->RSGetViewports(&count,&vp);
                if (vp.Height>0) lightning::draw(device,ctx,vp.Width/vp.Height,
                    project(blade.guard),project(blade.middle),project(blade.tip));
                break;
            }
        }
        ctx->OMSetDepthStencilState(previousDepth.Get(),stencilRef);
        ctx->OMSetBlendState(previousBlend.Get(),blendFactor,sampleMask);
        ctx->PSSetShader(gpu.pixelShader.Get(),nullptr,0);
    }
    if (relight) {
        ID3D11Buffer *buffers[]={formerView.Get(),formerRig.Get()};
        ctx->PSSetConstantBuffers(1,2,buffers);
        ctx->PSSetShaderResources(1,1,formerShadow.GetAddressOf());ctx->PSSetSamplers(1,1,formerSampler.GetAddressOf());
    } else ctx->PSSetConstantBuffers(1,1,formerView.GetAddressOf());
}

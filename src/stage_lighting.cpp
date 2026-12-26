#include "stage_lighting.h"
#include "stage_shadows.h"
#include "museum_gallery.h"
#include "crystal_lake.h"
#include "survival_arena.h"
#include "debug_menu.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>
#include <d3d11.h>
#include <wrl/client.h>

extern "C" {
#include "kernel/nv2a_vsh_interp.h"
ptrdiff_t xbox_GetMemoryOffset(void);
}

namespace {
using Microsoft::WRL::ComPtr;
using Float4=std::array<float,4>;
constexpr unsigned gridSide=96, capacity=255;
struct Light {float x,y,z,radius,red,green,blue,downward;};
struct Material {uint32_t offset,role;};
struct Stage {
    struct {uint32_t district, resident,reserved,signatureOffset,signature,materials,lights;} header{};
    std::vector<Material> materials;
    std::vector<Light> lights;
};
struct Style {Float4 ambient,key,direction,mist,effects;};
struct Rig {std::array<Light,capacity> sources; Style style; Float4 grid;};
struct Camera {float right[4],up[4],forward[4],raster[4],depth[4];};
static_assert(sizeof(Light)==32 && sizeof(Style)==80 && sizeof(Rig)==capacity*32+96);

const std::vector<Stage> &stages() {
    static const auto records=[] {
        std::vector<Stage> result;
        std::ifstream f("media/lighting/stage-lights.bin",std::ios::binary);
        char magic[4]{}; uint32_t count{};
        if (!f.read(magic,4) || std::memcmp(magic,"SLT1",4) || !f.read(reinterpret_cast<char*>(&count),4) || count!=15) {
            std::fprintf(stderr,"[LIGHTS] Stage fixture catalog unavailable\n");
            return result;
        }
        result.resize(count);
        for (auto &stage:result) {
            auto &h=stage.header;
            if (!f.read(reinterpret_cast<char*>(&h),sizeof h) || h.district<1 || h.district>9 ||
                h.materials>1024 || h.lights>=capacity || h.resident<4 || h.signatureOffset>h.resident-4) return std::vector<Stage>{};
            stage.materials.resize(h.materials); stage.lights.resize(h.lights);
            if (!f.read(reinterpret_cast<char*>(stage.materials.data()),h.materials*sizeof(Material)) ||
                (h.lights && !f.read(reinterpret_cast<char*>(stage.lights.data()),h.lights*sizeof(Light)))) return std::vector<Stage>{};
        }
        return result;
    }();
    return records;
}

// Ambient/hemisphere, directional key, direction toward it, distance haze,
// and bloom threshold, bloom gain, contact shadow opacity and shadow reach.
Style styleFor(unsigned district) {
    const Style street={{.63f,.72f,.84f,.14f},{.035f,.065f,.12f,0},{-.46f,.76f,-.46f,0},
                        {.135f,.168f,.22f,.15f},{.56f,.56f,.52f,26}};
    switch (district) {
    case 1: case 2: return street;
    case 3: return {{.78f,.77f,.75f,.095f},{.14f,.115f,.082f,0},{-.46f,.82f,.34f,0},
                    {.17f,.145f,.12f,.048f},{.57f,.44f,.47f,19}};
    case 4: return {{.66f,.73f,.84f,.13f},{.115f,.14f,.19f,0},{.49f,.65f,-.58f,0},
                    {.15f,.185f,.23f,.13f},{.56f,.54f,.53f,27}};
    case 5: return {{.76f,.71f,.68f,.13f},{.26f,.17f,.105f,0},{-.76f,.48f,-.44f,0},
                    {.255f,.205f,.18f,.12f},{.57f,.51f,.56f,31}};
    case 6: return {{.68f,.73f,.68f,.11f},{.13f,.21f,.12f,0},{.52f,.73f,.44f,0},
                    {.13f,.18f,.145f,.13f},{.55f,.55f,.52f,25}};
    case 7: return {{.73f,.77f,.74f,.10f},{.12f,.22f,.16f,0},{-.49f,.79f,.36f,0},
                    {.115f,.16f,.135f,.08f},{.56f,.55f,.50f,20}};
    case 8: return {{.79f,.72f,.66f,.13f},{.28f,.18f,.11f,0},{.76f,.47f,-.45f,0},
                    {.26f,.18f,.14f,.115f},{.61f,.47f,.57f,32}};
    case 9: return {{.72f,.67f,.78f,.12f},{.18f,.12f,.24f,0},{.44f,.79f,-.42f,0},
                    {.16f,.12f,.19f,.10f},{.55f,.54f,.51f,24}};
    default: return {{.85f,.90f,.96f,.075f},{.10f,.14f,.18f,0},{-.57f,.39f,-.72f,0},
                     {.24f,.32f,.41f,.10f},{.81f,.33f,.46f,25}};
    }
}

std::atomic<uint64_t> registration{};
std::atomic<uint64_t> textureGeneration{1};
// Capture the world lens before the guest borrows its camera for the pickup renderer.
using WorldSnapshot=stage_camera::Snapshot;
WorldSnapshot snapshot{},previousSnapshot{};
// The render thread pins a single capture for shading, shadows and presentation.
WorldSnapshot frameSnapshot{};
unsigned capturedFrame=~0u;
std::mutex snapshotMutex;
ComPtr<ID3D11ShaderResourceView> cells;
ComPtr<ID3D11Buffer> lightBuffer,cameraBuffer;
uint64_t checkedId{},rigId{};
unsigned checkedFrame=~0u,checkedWidth,checkedHeight,worldSurface,district{},rigDistrict{};
bool enabled{};
Float4 worldViewport{};
Camera lastCamera{};

const Stage *selected(uint64_t id) {
    const unsigned index=unsigned(id>>32);
    return index ? &stages()[index-1] : nullptr;
}
void checkFrame(unsigned frame,unsigned width,unsigned height) {
    auto id=registration.load(std::memory_order_acquire);
    if (frame==checkedFrame && id==checkedId && width==checkedWidth && height==checkedHeight) return;
    checkedFrame=frame; checkedId=id; checkedWidth=width; checkedHeight=height; worldSurface=0;
    const auto *stage=selected(id);
    district=stage ? stage->header.district : 0;
    if (district==1 && !_stricmp(reinterpret_cast<const char*>(xbox_GetMemoryOffset()+0x163e5a0),"MAPS\\ARCBIN\\CRYSTALLAKE.BIN")) district=10;
    enabled=district && recomp_enhanced_lighting() &&
            *reinterpret_cast<const uint32_t*>(xbox_GetMemoryOffset()+0x16d5d0)==1;
}
Float4 submittedViewport() {
    const float *scale=nv2a_vsh_constant(58),*offset=nv2a_vsh_constant(59);
    return {scale[0],scale[1],offset[0],offset[1]};
}

bool prepareRig(ID3D11Device *device) {
    if (rigId==checkedId && rigDistrict==district && cells) return true;
    auto &list=selected(checkedId)->lights;
    const unsigned count=district==10 ? 0 : unsigned(list.size());
    Rig rig{};
    rig.style=styleFor(district);
    std::copy_n(list.begin(),count,rig.sources.begin());
    float xmin=0,zmin=0,xmax=0,zmax=0;
    if (count) {
        xmin=xmax=list[0].x; zmin=zmax=list[0].z;
        for (unsigned i=0;i<count;++i) {
            const auto &l=list[i];
            xmin=std::min(xmin,l.x-l.radius); zmin=std::min(zmin,l.z-l.radius);
            xmax=std::max(xmax,l.x+l.radius); zmax=std::max(zmax,l.z+l.radius);
        }
    }
    const float cellSize=std::max(20.f,std::max(xmax-xmin,zmax-zmin)/gridSide+.01f);
    rig.grid={xmin,zmin,1.f/cellSize,0};
    std::array<std::array<uint8_t,16>,gridSide*gridSide> grid{};
    std::vector<std::pair<float,unsigned>> candidates;
    candidates.reserve(count);
    for (unsigned z=0;z<gridSide;++z) for (unsigned x=0;x<gridSide;++x) {
        candidates.clear();
        for (unsigned i=0;i<count;++i) {
            const auto &l=list[i];
            float dx=std::max(0.f,std::abs(l.x-xmin-(x+.5f)*cellSize)-.5f*cellSize);
            float dz=std::max(0.f,std::abs(l.z-zmin-(z+.5f)*cellSize)-.5f*cellSize);
            float falloff=1-(dx*dx+dz*dz)/(l.radius*l.radius);
            if (falloff>0) candidates.emplace_back(-falloff*std::max({l.red,l.green,l.blue}),i);
        }
        const auto used=std::min<size_t>(16,candidates.size());
        if (candidates.size()>used) std::partial_sort(candidates.begin(),candidates.begin()+used,candidates.end());
        for (size_t i=0;i<used;++i) grid[z*gridSide+x][i]=uint8_t(candidates[i].second+1);
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width=td.Height=gridSide; td.ArraySize=td.MipLevels=td.SampleDesc.Count=1;
    td.Format=DXGI_FORMAT_R32G32B32A32_UINT; td.Usage=D3D11_USAGE_IMMUTABLE; td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{grid.data(),gridSide*16,0};
    ComPtr<ID3D11Texture2D> table; ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11Buffer> lamps;
    D3D11_BUFFER_DESC desc{}; desc.ByteWidth=sizeof(Rig); desc.Usage=D3D11_USAGE_IMMUTABLE; desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA lampData{&rig,0,0};
    if (FAILED(device->CreateTexture2D(&td,&data,&table)) || FAILED(device->CreateShaderResourceView(table.Get(),nullptr,&view)) ||
        FAILED(device->CreateBuffer(&desc,&lampData,&lamps))) return false;
    desc.ByteWidth=sizeof(Camera); desc.Usage=D3D11_USAGE_DEFAULT;
    if (!cameraBuffer && FAILED(device->CreateBuffer(&desc,nullptr,&cameraBuffer))) return false;
    cells=view; lightBuffer=lamps; rigId=checkedId; rigDistrict=district;
    std::fprintf(stderr,"[LIGHTS] District %u ready with %u local fixtures\n",district,count);
    return true;
}

bool menuOwnsView() {
    const auto mem=xbox_GetMemoryOffset();
    auto value=[&](unsigned addr) {return *reinterpret_cast<const uint32_t*>(mem+addr);};
    return value(0x16d5d0)!=1 || value(0x163d21c) || value(0x1628158) ||
           value(0x16379ac) || value(0x165a040) || value(0x163d388);
}
}

extern "C" void recomp_capture_stage_camera() {
    const auto mem=xbox_GetMemoryOffset();
    WorldSnapshot next{};
    next.stage=registration.load(std::memory_order_acquire);
    if (!next.stage) return;
    next.generation=textureGeneration.load(std::memory_order_acquire);
    next.overlay=menuOwnsView();
    const auto actor=*reinterpret_cast<const uint32_t*>(mem+0x1619bdc);
    if (actor>=0x80000000u && actor<0x83ffff00u) {
        next.actor=actor;
        std::memcpy(next.player,reinterpret_cast<const void*>(mem+actor+0x98),sizeof next.player);
        next.player[1]+=6.5f; // center the follow target between Ash's head and boots
    }
    std::memcpy(next.view.data(),reinterpret_cast<const void*>(mem+0x1651df4),64);
    std::memcpy(next.projection.data(),reinterpret_cast<const void*>(mem+0x1370340),64);
    std::lock_guard<std::mutex> lock(snapshotMutex);
    previousSnapshot=snapshot;
    snapshot=next;
}

uint64_t stage_texture_generation(unsigned texture,size_t bytes) {
    const auto id=registration.load(std::memory_order_acquire);
    const auto *stage=selected(id);
    if (!stage || stage->materials.empty()) return 0;
    const unsigned off=texture-uint32_t(id);
    if (off<stage->materials.front().offset || off>=stage->header.resident || bytes>stage->header.resident-off) return 0;
    const auto it=std::lower_bound(stage->materials.begin(),stage->materials.end(),off,[](const Material &m,unsigned a){return m.offset<a;});
    if (it==stage->materials.end() || it->offset!=off) return 0;
    return textureGeneration.load(std::memory_order_acquire);
}

uint64_t stage_texture_epoch(){return textureGeneration.load(std::memory_order_acquire);}
bool stage_geometry_view(unsigned positionStream,const Nv2aSurface &s,float &biasX,float &biasY) {
    const auto id=registration.load(std::memory_order_acquire);
    const auto *stage=selected(id);
    if (!stage || stage->materials.empty() || positionStream-uint32_t(id)>=stage->materials.front().offset)
        return false;
    const auto vp=submittedViewport();
    if (!(vp[0]>0 && vp[1]<0)) return false;
    // Use the same raster origin as the submitted scenery, including the
    // half-pixel offset on the full Xbox viewport.
    biasX=2.f*s.aa_sx*vp[2]/s.width-1.f;
    biasY=1.f-2.f*s.aa_sy*vp[3]/s.height;
    return std::abs(biasX)<.01f && std::abs(biasY)<.01f;
}

const stage_camera::Snapshot &stage_world_camera(unsigned frame) {
    // Render thread only. Lock once, even when reflections are enabled without
    // enhanced lighting. Never bring a camera across a reload of the same map.
    const auto id=registration.load(std::memory_order_acquire);
    const auto epoch=textureGeneration.load(std::memory_order_acquire);
    if (capturedFrame==frame && frameSnapshot.stage==id && frameSnapshot.generation==epoch)
        return frameSnapshot;
    const auto vp=submittedViewport();
    std::lock_guard<std::mutex> lock(snapshotMutex);
    if (!id || snapshot.stage!=id || snapshot.generation!=epoch) {
        frameSnapshot={};
        return frameSnapshot;
    }
    frameSnapshot=stage_camera::select(snapshot,previousSnapshot,nv2a_vsh_constant(100),
                                      nv2a_vsh_constant(101),nv2a_vsh_constant(103),vp[0],-vp[1],
                                      survival::activeArena()!=nullptr);
    // The forced notebook can draw many frames without advancing the world
    // camera. Do not feed the notebook or a pickup back into the environment.
    frameSnapshot.overlay=frameSnapshot.overlay || menuOwnsView();
    capturedFrame=frame;
    return frameSnapshot;
}

bool stage_frame_camera(unsigned frame,FrameCamera &out,const Nv2aSurface &s,float *depth) {
    const unsigned w=s.width,h=s.height;
    const auto &current=stage_world_camera(frame);
    if (!w || !h || !current.stage || current.stage!=registration.load(std::memory_order_acquire)) return false;
    std::copy(current.view.begin(),current.view.end(),out.v);
    const auto &p=current.projection;
    out.fx=s.aa_sx*p[0]/w;
    out.fy=s.aa_sy*p[5]/h;
    out.stage=current.stage;
    out.actor=current.actor;
    std::copy_n(current.player,3,out.player);
    const float range=((s.format>>4)&15)==1 ? 65535.f : 16777215.f;
    depth[0]=1-p[10]/range;
    depth[1]=p[14]/range;
    return out.fx>0 && out.fy<0 && p[11]==1 && depth[1]>0;
}

void register_stage_lights(const void *graphics,uint32_t bytes,uint32_t base) {
    const auto &catalog=stages();
    for (size_t i=0;i<catalog.size();++i) {
        const auto &h=catalog[i].header;
        if (bytes!=h.resident && bytes!=h.reserved && bytes!=((h.resident+127)&~127u) &&
            bytes!=((h.reserved+127)&~127u)) continue;
        if (bytes<4 || h.signatureOffset>bytes-4) continue;
        uint32_t word;
        std::memcpy(&word,static_cast<const uint8_t*>(graphics)+h.signatureOffset,4);
        if (word!=h.signature) continue;
        textureGeneration.fetch_add(1,std::memory_order_release);
        registration.store((uint64_t(i+1)<<32)|base,std::memory_order_release);
        return;
    }
    auto previous=registration.load();
    if (auto *stage=selected(previous)) {
        uint32_t oldBase=uint32_t(previous);
        if (base<uint64_t(oldBase)+stage->header.resident && oldBase<uint64_t(base)+bytes &&
            registration.compare_exchange_strong(previous,0))
            textureGeneration.fetch_add(1,std::memory_order_release);
    }
}

bool stage_light_view(unsigned frame,unsigned surface) {
    return enabled && checkedFrame==frame && worldSurface && surface==worldSurface;
}
void bind_stage_lights(ID3D11DeviceContext *ctx) {
    ID3D11Buffer *buffers[]={cameraBuffer.Get(),lightBuffer.Get()};
    ctx->PSSetConstantBuffers(2,2,buffers);
    ctx->PSSetShaderResources(5,1,cells.GetAddressOf());
}
unsigned stage_light_material(ID3D11Device *device,ID3D11DeviceContext *ctx,const Nv2aSurface &s,
                              const Nv2aTexture &texture,unsigned frame,unsigned width,unsigned height,bool writesDepth,unsigned positionStream) {
    checkFrame(frame,width,height);
    if (!enabled) return 0;
    const auto &materials=selected(checkedId)->materials;
    const auto offset=texture.offset-uint32_t(checkedId);
    auto it=std::lower_bound(materials.begin(),materials.end(),offset,[](const Material &m,unsigned off){return m.offset<off;});
    const bool mapped=it!=materials.end() && it->offset==offset && district!=10;
    const bool stageGeometry=!materials.empty() && positionStream-uint32_t(checkedId)<materials.front().offset;
    unsigned flags=mapped ? it->role : (stageGeometry ? 1u : 10u);
    unsigned role=flags&255;
    if (role==8) return 0;
    if (!worldSurface) {
        const auto vp=submittedViewport();
        if (!writesDepth || !(vp[0]>0 && vp[1]<0)) return 0;
        if (!prepare_custom_stage_light_view(device,ctx,s,frame,width,height)) return 0;
    }
    if (worldSurface!=s.color_va || submittedViewport()!=worldViewport) return 0;
    if (!writesDepth && role!=5 && role!=6 && role!=7 && role!=9) return 0;
    return role;
}
bool prepare_custom_stage_light_view(ID3D11Device *device,ID3D11DeviceContext *ctx,const Nv2aSurface &s,
                                     unsigned frame,unsigned width,unsigned height) {
    checkFrame(frame,width,height);
    if (!enabled) return false;
    if (worldSurface) return worldSurface==s.color_va;
    const auto vp=submittedViewport();
    const auto &cameraState=stage_world_camera(frame);
    if (cameraState.stage!=checkedId) return false;
    const auto *v=cameraState.view.data(),*p=cameraState.projection.data();
    if (!width || !height || !s.aa_sx || !s.aa_sy || !(p[0]>1 && p[5]<-1 && p[11]==1 && p[14]>0) || !prepareRig(device)) return false;
    Camera camera{};
    // The antialiasing factors are unsigned. Negate after conversion so a
    // negative vertical lens cannot wrap to a nearly zero reconstructed axis.
    const float sx=2.f*s.aa_sx*p[0]/s.width, sy=-2.f*s.aa_sy*p[5]/s.height;
    if (!(sx>.05f && sx<100.f && sy>.05f && sy<100.f)) return false;
    for (unsigned i=0;i<3;++i) {
        camera.right[i]=v[4*i]/sx; camera.up[i]=v[4*i+1]/sy; camera.forward[i]=v[4*i+2];
    }
    float *axes[]={camera.right,camera.up,camera.forward};
    for (unsigned i=0;i<3;++i) axes[i][3]=-(v[4*i]*v[12]+v[4*i+1]*v[13]+v[4*i+2]*v[14]);
    camera.raster[0]=2.f/width; camera.raster[1]=-2.f/height;
    // Preserve the Xbox raster center bias only on the full world viewport.
    const bool full=vp[0]*2*s.aa_sx==s.width && -vp[1]*2*s.aa_sy==s.height;
    camera.raster[2]=full ? -vp[2]/vp[0] : -1.f;
    camera.raster[3]=full ? -vp[3]/vp[1] : 1.f;
    const float range=((s.format>>4)&15)==1 ? 65535.f : 16777215.f;
    camera.depth[0]=1-p[10]/range; camera.depth[1]=p[14]/range;
    lastCamera=camera;
    ctx->UpdateSubresource(cameraBuffer.Get(),0,nullptr,&camera,0,0);
    worldSurface=s.color_va; worldViewport=vp;
    return true;
}

void bind_stage_shadow_camera(ID3D11DeviceContext *ctx) {
    ctx->VSSetConstantBuffers(2,1,cameraBuffer.GetAddressOf());
}
StageShadowLights stage_shadow_lights() {
    StageShadowLights result{};
    const auto style=styleFor(district);
    std::copy_n(style.direction.begin(),3,result.direction.begin());
    result.keyExtent=std::min(140.f,std::max(90.f,style.effects[3]*4.5f));
    const float eye[]={lastCamera.right[3],lastCamera.up[3],lastCamera.forward[3]};
    for (int i=0;i<3;++i) result.focus[i]=eye[i]+lastCamera.forward[i]*34.f;
    if (frameSnapshot.actor) {
        const float *p=frameSnapshot.player;
        const float feet[]={p[0],p[1]-6.5f,p[2]};
        float x=feet[0]-eye[0],y=feet[1]-eye[1],z=feet[2]-eye[2];
        if (x*x+y*y+z*z<110.f*110.f) std::copy_n(feet,3,result.focus.begin());
    }
    const auto *stage=selected(checkedId);
    if (!stage || district==10 || museum_world_visible()) return result;
    std::array<float,4> scores{};
    std::array<unsigned,4> ids{};
    for (unsigned i=0;i<stage->lights.size();++i) {
        const auto &l=stage->lights[i];
        if (l.downward<.35f) continue;
        const auto &p=result.focus;
        float dx=l.x-p[0],dy=l.y-p[1],dz=l.z-p[2],d2=dx*dx+dy*dy+dz*dz;
        float reach=l.radius+50.f;
        float score=(1-d2/(reach*reach))*(.21f*l.red+.72f*l.green+.07f*l.blue)/(1+.00048f*d2);
        for (unsigned k=0;k<scores.size() && score>0;++k) {
            if (score<=scores[k]) continue;
            for (unsigned j=unsigned(scores.size()-1);j>k;--j) {
                scores[j]=scores[j-1]; ids[j]=ids[j-1];
            }
            scores[k]=score; ids[k]=i+1;
            break;
        }
    }
    // Fade the last selected light at a tie so crossing between two lamps
    // does not abruptly swap their shadows.
    for (unsigned i=0;i<result.fixtures.size() && ids[i];++i) {
        const auto &l=stage->lights[ids[i]-1];
        float blend=std::min(1.f,(scores[i]-scores.back())/(.25f*scores[i]));
        result.fixtures[result.count++]={{l.x,l.y,l.z},l.radius,ids[i],blend*blend*(3.f-2.f*blend)};
    }
    std::sort(result.fixtures.begin(),result.fixtures.begin()+result.count,
              [](const auto &a,const auto &b){return a.id<b.id;});
    return result;
}

StageCasterSource stage_caster_source() {
    const auto *stage=selected(checkedId);
    if (!stage || stage->materials.empty() || district==10 || museum_world_visible()) return {};
    return {checkedId,uint32_t(checkedId),stage->header.resident,stage->materials.front().offset};
}
unsigned stage_caster_material(uint32_t offset) {
    const auto &list=selected(checkedId)->materials;
    auto it=std::lower_bound(list.begin(),list.end(),offset,[](const Material &m,uint32_t off){return m.offset<off;});
    return it!=list.end() && it->offset==offset ? it->role : 0;
}

bool stage_shadow_caster(unsigned frame,unsigned surface,unsigned texture,unsigned role) {
    if (!enabled || checkedFrame!=frame || (role>4 && role!=10)) return false;
    const bool custom=district==10 ? crystal_lake_world_visible() : district==3 && museum_world_visible();
    if (!custom) return role!=0;
    // Only live characters and equipment belong to the custom room or frozen lake.
    // Their first draw can precede the native world draw that establishes the camera.
    return (!worldSurface || (surface==worldSurface && submittedViewport()==worldViewport)) &&
           !stage_caster_material(texture-uint32_t(checkedId));
}

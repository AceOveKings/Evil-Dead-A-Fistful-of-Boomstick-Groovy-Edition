#pragma once
#include <cstdint>
#include <array>
#include <string>
#include <vector>
#include "sword_lightning.h"
struct ID3D11Device;
struct ID3D11DeviceContext;
extern "C" {
#include "kernel/nv2a_backend.h"
}

bool museum_world_visible();
void museum_position_moon();
void museum_tick_rex(float dt,bool inLobby,const float *eye,const float *target);
void museum_capture_world_camera(const Nv2aSurface &surface,const Nv2aBatch &batch,unsigned frame);
void draw_museum_gallery(ID3D11Device *device, ID3D11DeviceContext *context, const Nv2aSurface &surface,unsigned frame,
                         bool hasReflectionProbe=false);
int museum_aimed_exhibit(const float *eye, const float *target);
bool museum_has_bestiary();
bool museum_has_npcs();
bool museum_gallery_passable(float x,float z,float floor=48.f);

struct MuseumVertex { float x,y,z; uint32_t color; float u,v; };
struct MuseumMesh {
    std::vector<MuseumVertex> vertices;
    std::vector<uint16_t> indices;
    std::array<float,3> low{},high{};
    float radius{};
};
struct MuseumExhibit {
    float x,floor,z,nx,nz,halfWidth,halfDepth,height;
    std::wstring title,caption,description,stats,origin;
    bool creature{};
    bool royal{};
    uint32_t recollection{};  // Optional Ash recording on inspection.
};
// The gallery packs props in station space, independently of Ash's rig.
// Use the same guard, curved edge and point for the case and inspection.
inline lightning::Blade museum_sword_blade(const MuseumExhibit &s) {
    auto point=[&](float u,float y,float front) -> lightning::Point {
        return {s.x-u*s.nz+front*s.nx,s.floor+y,s.z+u*s.nx+front*s.nz};
    };
    return {point(-3.09f,8.24f,0),point(.92f,7.80f,-.09f),point(4.93f,8.77f,-.22f)};
}
const MuseumExhibit *museum_exhibit(int id);
const MuseumExhibit *museum_royal_exhibit();
float museum_reveal_light();
bool museum_gallery_walking(float x,float z,float floor=48.f);
struct PreviewBackdrop;
void draw_museum_inspection(int id,uint32_t *pixels,int stride,int w,int h,float yaw,float pitch,
                            const PreviewBackdrop *backdrop=nullptr);
void raster_museum_object(const MuseumMesh &mesh,const MuseumExhibit &station,
                          const std::vector<uint8_t> &atlas,unsigned side,unsigned levels,
                          uint32_t *pixels,int stride,int w,int h,float yaw,float pitch,const PreviewBackdrop *backdrop=nullptr);

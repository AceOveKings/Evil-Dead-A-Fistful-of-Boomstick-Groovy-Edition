#pragma once
#include <cstdint>
#include <cstddef>
#include "frame_interpolation.h"
#include "stage_camera.h"
struct ID3D11Device;
struct ID3D11DeviceContext;
extern "C" {
#include "kernel/nv2a_backend.h"
}

void register_stage_lights(const void *graphics, uint32_t bytes, uint32_t base);
uint64_t stage_texture_generation(unsigned texture, size_t bytes);
uint64_t stage_texture_epoch();
bool stage_geometry_view(unsigned positionStream, const Nv2aSurface &s, float &biasX, float &biasY);
unsigned stage_light_material(ID3D11Device *device, ID3D11DeviceContext *ctx,
                                 const Nv2aSurface &surface, const Nv2aTexture &texture,
                                 unsigned frame, unsigned width, unsigned height, bool writesDepth, unsigned positionStream);
bool stage_light_view(unsigned frame, unsigned surface);
bool prepare_custom_stage_light_view(ID3D11Device *device, ID3D11DeviceContext *ctx, const Nv2aSurface &surface,
                                     unsigned frame, unsigned width, unsigned height);
void bind_stage_lights(ID3D11DeviceContext *ctx);
const stage_camera::Snapshot &stage_world_camera(unsigned frame);
bool stage_frame_camera(unsigned frame,FrameCamera &out,const Nv2aSurface &surface,float *depth);

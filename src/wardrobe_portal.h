#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int recomp_wardrobe_holds_world(void);
enum { WARDROBE_POSE_SHORTS = 40*7 };
int recomp_wardrobe_pose(int16_t *joints, int16_t saved[WARDROBE_POSE_SHORTS]);
uint32_t recomp_wardrobe_transform_player(float original[16]);
void recomp_wardrobe_restore_player(uint32_t actor, const float original[16]);
#ifdef __cplusplus
}
#include <array>
struct WardrobeVortex {
    std::array<float,3> center{};
    float pull{}, time{}, burst{}, openness{};
};
bool wardrobe_vortex_visible();
bool wardrobe_vortex_frame(WardrobeVortex &frame);
struct ID3D11Device;
struct ID3D11DeviceContext;
extern "C" {
#include "kernel/nv2a_backend.h"
}
struct VortexFootprint {
    float u{},v{},inverseWidth{},inverseHeight{},depth{};
};
bool prepare_wardrobe_vortex(ID3D11Device *device);
void draw_wardrobe_vortex(ID3D11Device *device, ID3D11DeviceContext *context, const Nv2aSurface &surface,
                          VortexFootprint &footprint);
#endif

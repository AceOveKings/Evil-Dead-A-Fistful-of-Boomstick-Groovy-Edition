#pragma once
#include <stdint.h>
#include <d3d11.h>

#ifdef __cplusplus
extern "C" {
#endif
// Borrowed from the renderer for the lifetime of the window. Shared textures
// require both D3D11 devices to use the same physical adapter.
IDXGIAdapter *recomp_render_adapter(void);
uint32_t gpu_present_count(void);
// Device and frame history belong to the presenter. Zero suspends synthesis
// temporarily. Selecting a nonzero rate at or below 60 releases its buffers.
void frame_interpolation_set_rate(unsigned rate);
typedef struct {
    float v[16],fx,fy;
    uint64_t stage;
    float player[3];
    uint32_t actor;
} FrameCamera;
void frame_interpolation_share(ID3D11Device *,ID3D11DeviceContext *,ID3D11Texture2D *world,ID3D11Texture2D *ink,uint64_t stamp,const FrameCamera *);
unsigned frame_interpolation_rate(void);
int frame_interpolation_stage(ID3D11Device *device, ID3D11DeviceContext *context,
                              const uint32_t *pixels, unsigned w, unsigned h, uint64_t stamp);
int frame_interpolation_due(uint64_t now, int repaint);
void frame_interpolation_bind(ID3D11DeviceContext *context, uint64_t now);
void frame_interpolation_presented(uint64_t now, int success);
void frame_interpolation_wait(HANDLE ready);
void frame_interpolation_reset(void);
void frame_interpolation_shutdown(void);
#ifdef __cplusplus
}
#endif

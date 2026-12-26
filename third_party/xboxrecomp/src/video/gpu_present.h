/* D3D11 presentation for the framebuffer window (see gpu_present.c). */
#ifndef XBOX_GPU_PRESENT_H
#define XBOX_GPU_PRESENT_H
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
int  gpu_present_enabled(void);                 /* RECOMP_D3D_PRESENT=1 */
int  gpu_present_init(HWND hwnd, uint32_t width, uint32_t height);
/* width*height B8G8R8A8; returns 1 only when the present waited for vsync
 * (so the caller need not sleep), 0 when unpaced or nothing was shown. */
int  gpu_present_frame(const uint32_t *pixels, uint32_t width, uint32_t height);
int  gpu_present_frame_aspect(const uint32_t *pixels, uint32_t width, uint32_t height,
                              uint32_t aspect_w, uint32_t aspect_h);
int  gpu_present_active(void);
/* These calls run on the swap chain's owning window thread. */
int  gpu_present_set_exclusive(int enabled);
int  gpu_present_is_exclusive(void);
enum FbWindowMode { FB_WINDOWED, FB_BORDERLESS, FB_FULLSCREEN };
/* Configure before window creation. Requests from the game or a shortcut
 * are applied on the window thread. The listener receives the applied mode. */
void xbox_FramebufferConfigureWindowMode(int initial, void (*changed)(int));
int  xbox_FramebufferWindowMode(void);
void xbox_FramebufferRequestWindowMode(int mode);
#ifdef RECOMP_FRAME_INTERPOLATION
int gpu_present_stage_game_frame(const uint32_t *pixels, uint32_t width, uint32_t height, uint64_t time);
void gpu_present_timed_frame(uint32_t width, uint32_t height);
#endif
/* Safe from the game thread. Returns -1 when there is no swap chain. */
int  gpu_present_get_vsync(void);
void gpu_present_set_vsync(int enabled);
void gpu_present_shutdown(void);
#ifdef __cplusplus
}
#endif
#endif
#endif

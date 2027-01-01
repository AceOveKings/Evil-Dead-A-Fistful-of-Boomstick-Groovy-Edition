/**
 * Show the guest framebuffer in a window.
 *
 * The title renders into its own framebuffer in guest RAM and tells the kernel
 * where it is through AvSetDisplayMode; on hardware the CRTC scans that memory
 * out. Nothing here scans anything out, so however much of the GPU is
 * implemented, none of it is observable. This is the other half: a window that
 * reads that memory and puts it on screen.
 *
 * Deliberately plain GDI rather than the D3D8 layer. The point is to display
 * whatever the guest actually wrote, so the fewer stages between guest memory
 * and the screen the better -- and it must keep working while the D3D8 layer
 * is busy with something else, such as the FMV player's own window.
 * RECOMP_D3D_PRESENT=1 shows the same frames through a D3D11 swap chain of
 * the window's own instead (gpu_present.c): scaled on the GPU, vsync-paced.
 *
 * The framed window fits the work area unless RECOMP_WINDOW_SCALE specifies
 * an integer scale. F11 and Alt+Enter switch between the framed window and
 * the last monitor mode. RECOMP_FULLSCREEN=1 defaults to borderless.
 *
 * Off unless RECOMP_FB_WINDOW is set.
 */
#include <stdint.h>

#if defined(_WIN32)
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "display_gamma_simd.h"
/* Which keys are down, for the pad stand-in in src/input: this window
 * records them in the shared key table (src/input/keyboard.c).
 *
 * GetAsyncKeyState looked like the cheaper way to ask and does not work
 * here: it reads a state Wine keeps for the X server, and a guest process
 * drawing through GDI never sees it change. The window that has the focus
 * is the thing that receives the keys, so that is what has to remember
 * them. */
#include "keyboard.h"   /* src/input */
#include "gpu_present.h"
#ifdef RECOMP_FRAME_INTERPOLATION
#include "frame_interpolation.h"
#include "platform/host_time.h"
static uint64_t s_pending_time, s_display_time;
#endif
#include "recomp_exit_hook.h"   /* src/platform */
#include <stdbool.h>
#include "pvideo_scanout.h"
#include "../nv2a/nv2a_mmio_hook.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);

static volatile LONG s_fb_running;
static volatile LONG s_client_extent;
static volatile LONG s_left_click, s_menu_move;
/* Optional menu input. Queue key edges before the keyboard is folded into
 * a virtual pad. Text entry needs order, repeated letters and short taps. */
static SRWLOCK menu_lock=SRWLOCK_INIT;
static unsigned char menu_keys[32];
static unsigned menu_read, menu_write;
static int menu_listening;
void xbox_FramebufferMenuKeys(int mode)
{
    AcquireSRWLockExclusive(&menu_lock);
    menu_listening=mode;
    menu_read=menu_write=0;
    ReleaseSRWLockExclusive(&menu_lock);
}
unsigned xbox_FramebufferNextMenuKey(void)
{
    AcquireSRWLockExclusive(&menu_lock);
    unsigned key=menu_read==menu_write ? 0 : menu_keys[menu_read++ % sizeof menu_keys];
    ReleaseSRWLockExclusive(&menu_lock);
    return key;
}
unsigned xbox_FramebufferTakeLeftClick(void)
{
    return (unsigned)InterlockedExchange(&s_left_click, 0);
}
unsigned xbox_FramebufferTakeMenuMove(void)
{
    return (unsigned)InterlockedExchange(&s_menu_move, 0);
}
/* The bindings editor also needs short mouse taps and modifier keys.
 * Keep these out of the cheat menu's text queue. */
static void fb_queue_menu_key(unsigned vk, int binding_only)
{
    AcquireSRWLockExclusive(&menu_lock);
    if ((menu_listening==XBOX_MENU_KEYS_BINDINGS || (menu_listening==XBOX_MENU_KEYS_TEXT && !binding_only)) &&
        menu_write-menu_read<sizeof menu_keys)
        menu_keys[menu_write++ % sizeof menu_keys]=(unsigned char)vk;
    ReleaseSRWLockExclusive(&menu_lock);
}
unsigned xbox_FramebufferClientExtent(void)
{
    unsigned extent = (unsigned)InterlockedCompareExchange(&s_client_extent,0,0);
    if (extent) return extent;
    return MAKELONG(GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN));
}
static volatile LONG s_desktop_input, s_desktop_buttons, s_controller_cursor;
/* The input thread requests a mode. Only the window thread owns the clip.
 * Accumulate counts until the camera actually updates, independently of
 * how often the game polls the pad or presents interpolated frames. */
static volatile LONG s_look_requested, s_mouse_dx, s_mouse_dy, s_mouse_wheel;
static BOOL s_mouse_clipped, s_mouse_raw;
static POINT s_mouse_restore, s_mouse_center;

void xbox_FramebufferMouseLook(int enabled)
{
    if (InterlockedExchange(&s_look_requested, enabled != 0) != (enabled != 0)) {
        InterlockedExchange(&s_left_click, 0);
        InterlockedExchange(&s_menu_move, 0);
        InterlockedExchange(&s_mouse_dx, 0);
        InterlockedExchange(&s_mouse_dy, 0);
        InterlockedExchange(&s_mouse_wheel, 0);
    }
}
void xbox_FramebufferTakeMotion(int *dx, int *dy)
{
    *dx = InterlockedExchange(&s_mouse_dx, 0);
    *dy = InterlockedExchange(&s_mouse_dy, 0);
}
int xbox_FramebufferTakeWheel(void)
{
    return InterlockedExchange(&s_mouse_wheel, 0);
}
unsigned xbox_FramebufferDesktopButtonPresses(void)
{
    return (unsigned)InterlockedCompareExchange(&s_desktop_buttons,0,0);
}
void xbox_FramebufferControllerCursor(int controller)
{
    InterlockedExchange(&s_controller_cursor,controller != 0);
    if (controller) InterlockedExchange(&s_menu_move,0);
}
static void (*s_focus_listener)(int);
void xbox_FramebufferSetFocusListener(void (*listener)(int))
{
    s_focus_listener = listener;  /* Registered before the window is created. */
}
static void (*s_launcher_listener)(HWND, int);
static HWND s_launcher;
static PVOID volatile s_launcher_target;
enum { FB_PAD_LAUNCHER = WM_APP + 1 };
static UINT s_options_saved;
static volatile LONG s_options_changed;
void xbox_FramebufferSetLauncherListener(HWND launcher, void (*listener)(HWND, int))
{
    s_launcher = launcher;
    s_launcher_listener = listener;
    s_options_saved = RegisterWindowMessageW(L"GroovyEdition.OptionsSaved");
}
/* The pad filter holds the menu lock. Dispatch on the same window thread as F1. */
int xbox_FramebufferRequestLauncher(int pad_kind)
{
    HWND h = (HWND)InterlockedCompareExchangePointer(&s_launcher_target, NULL, NULL);
    return h && pad_kind && PostMessageW(h, FB_PAD_LAUNCHER, pad_kind, 0);
}
int xbox_FramebufferTakeOptionsChange(void)
{
    return InterlockedExchange(&s_options_changed, 0) != 0;
}
unsigned xbox_FramebufferDesktopActivity(void)
{
    return (unsigned)InterlockedCompareExchange(&s_desktop_input, 0, 0);
}
static volatile LONG s_movie_visible;
/* Optional title-owned overlay on the host's display copy. Register before
 * starting the window. Guest surfaces are never modified by this callback. */
static void (*s_title_overlay)(uint32_t *, unsigned, unsigned);
void xbox_FramebufferSetOverlay(void (*paint)(uint32_t *, unsigned, unsigned))
{
    s_title_overlay = paint;
}

static uint32_t      s_fb_va, s_fb_pitch, s_fb_width = 640, s_fb_height = 480;
/* Guest pitch and addresses stay in Xbox units. A hardware renderer can
 * publish an independently sized host scanout before the window starts. */
static uint32_t s_host_width, s_host_height; /* window thread after startup */
static int s_host_configured;
static uint32_t s_frame_width, s_frame_height;
/* The renderer writes one host frame and the window paints another. Only the
 * pending frame is shared. Exchanging pointers keeps pixel writes
 * and window presentation outside the critical section. */
typedef struct { uint32_t *pixels; size_t capacity; } HostFrame;
static HostFrame s_host_write, s_host_pending;
static int s_host_frame_pending;
static size_t s_rgb_capacity;
static HANDLE s_host_frame_ready;
static uint64_t s_host_generation;

/* DirectShow produces movie samples on its own thread. The display thread
 * alone owns the swap chain and consumes the newest complete picture. */
static SRWLOCK s_movie_lock = SRWLOCK_INIT;
static HostFrame s_movie_frame;
static unsigned s_movie_w, s_movie_h, s_movie_aspect_w, s_movie_aspect_h;
static int s_movie_dirty;

void xbox_FramebufferMovieVisible(int visible)
{
    AcquireSRWLockExclusive(&s_movie_lock);
    InterlockedExchange(&s_movie_visible, visible);
    /* A click during a video belongs to the video, never the next menu. */
    InterlockedExchange(&s_left_click, 0);
    InterlockedExchange(&s_menu_move, 0);
    if (visible) s_movie_dirty = 1;
    else {
        free(s_movie_frame.pixels);
        s_movie_frame = (HostFrame){0};
        s_movie_w = s_movie_h = 0;
        s_movie_dirty = 0;
    }
    ReleaseSRWLockExclusive(&s_movie_lock);
    if (s_host_frame_ready) SetEvent(s_host_frame_ready);
}

void xbox_FramebufferMovieFrame(const uint8_t *pixels, unsigned width, unsigned height,
                                int bottom_up, unsigned aspect_w, unsigned aspect_h)
{
    if (!pixels || !width || !height || width > 4096 || height > 4096 ||
        !aspect_w || !aspect_h) return;
    size_t row = (size_t)width * 4, size = row * height;
    AcquireSRWLockExclusive(&s_movie_lock);
    if (s_movie_visible) {
        if (s_movie_frame.capacity < size) {
            void *next = realloc(s_movie_frame.pixels, size);
            if (next) {
                s_movie_frame.pixels = next;
                s_movie_frame.capacity = size;
            }
        }
        if (s_movie_frame.capacity >= size) {
            if (bottom_up) {
                for (unsigned y = 0; y < height; ++y)
                    memcpy(s_movie_frame.pixels + (size_t)y * width, pixels + (height - 1 - y) * row, row);
            } else {
                memcpy(s_movie_frame.pixels, pixels, size);
            }
            s_movie_w = width; s_movie_h = height;
            s_movie_aspect_w = aspect_w; s_movie_aspect_h = aspect_h;
            s_movie_dirty = 1;
        }
    }
    ReleaseSRWLockExclusive(&s_movie_lock);
    if (s_host_frame_ready) SetEvent(s_host_frame_ready);
}
static uint32_t output_width(void) { return s_host_width ? s_host_width : s_fb_width; }
static uint32_t output_height(void) { return s_host_height ? s_host_height : s_fb_height; }

void xbox_FramebufferConfigureHostSize(uint32_t width, uint32_t height)
{
    if (!s_fb_running && width && height && width <= 8192 && height <= 4096) {
        if (!s_host_frame_ready)
            s_host_frame_ready = CreateEventW(NULL, FALSE, FALSE, NULL);
        s_host_configured = 1;
        s_host_width = width;
        s_host_height = height;
    }
}

static uint32_t     *s_rgb;           /* converted 32-bit copy for GDI */

/* A finished frame, taken at the flip and shown until the next one.
 *
 * The window used to convert straight out of guest memory every 16 ms. Even
 * pointed at the buffer the title had just finished, that races the executor
 * drawing the next frame into the other one and, whenever the two swap, puts
 * a half-drawn image on the screen -- which is the flicker. Copying the
 * finished frame once per flip means the window never reads memory the
 * rasteriser is writing, so what it shows cannot be half of anything.
 *
 * The lock also protects the window's copy: two flips can otherwise reuse
 * the buffer the window is still reading. */
static uint32_t     *s_present[2];
static LONG          s_present_idx = -1;   /* -1 until the first flip */
static SRWLOCK       s_present_lock = SRWLOCK_INIT;

/* The last PVIDEO frame shown. A frame stays on screen until the next one or
 * STOP, but once its bank is consumed the title may reuse the memory, so the
 * pixels are kept here rather than read again. */
static uint8_t      *s_pvideo_source;
static size_t        s_pvideo_bytes;
static unsigned      s_pvideo_bank;
static uint32_t      s_pvideo_regs[0x1000 / 4];

/* Draw the video overlay over s_rgb: a newly submitted bank if there is one
 * (copied, drawn, then handed back to the title), else the last frame. */
static void fb_overlay(void)
{
    uint32_t regs[0x1000 / 4];
    unsigned bank;
    bool presented = false;

    if (!s_rgb || !nv2a_hook_pvideo_snapshot(regs)) return;
    if ((regs[NV_PVIDEO_STOP / 4] & 1u) ||
        (s_pvideo_source &&
         regs[(NV_PVIDEO_SIZE_IN + s_pvideo_bank * 4) / 4] == UINT32_MAX)) {
        free(s_pvideo_source);
        s_pvideo_source = NULL;
        if (regs[NV_PVIDEO_STOP / 4] & 1u) return;
    }
    for (bank = 0; bank < 2; ++bank) {
        uint64_t physical = (uint64_t)regs[(NV_PVIDEO_BASE + bank * 4) / 4] +
                            regs[(NV_PVIDEO_OFFSET + bank * 4) / 4];
        unsigned pitch = regs[(NV_PVIDEO_FORMAT + bank * 4) / 4] & NV_PVIDEO_FORMAT_PITCH;
        unsigned height = (regs[(NV_PVIDEO_SIZE_IN + bank * 4) / 4] >> 16) & 0x7ff;
        uint64_t bytes = (uint64_t)pitch * height;
        uintptr_t va;
        MEMORY_BASIC_INFORMATION mapping;
        uint8_t *snapshot;

        if (!(regs[NV_PVIDEO_BUFFER / 4] & (1u << (bank * 4u)))) continue;
        if (!bytes || physical + bytes > 0x04000000u) continue;
        va = (uintptr_t)(0x80000000u + (uint32_t)physical) +
             (uintptr_t)xbox_GetMemoryOffset();
        if (!VirtualQuery((const void *)va, &mapping, sizeof(mapping)) ||
            mapping.State != MEM_COMMIT ||
            (mapping.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            bytes > mapping.RegionSize - (size_t)(va - (uintptr_t)mapping.BaseAddress))
            continue;
        snapshot = (uint8_t *)malloc((size_t)bytes);
        if (!snapshot) continue;
        memcpy(snapshot, (const void *)va, (size_t)bytes);
        if (!pvideo_scanout(regs, snapshot, (size_t)bytes, s_rgb,
                            s_fb_width, s_fb_height, bank)) {
            free(snapshot);
            continue;
        }
        free(s_pvideo_source);
        s_pvideo_source = snapshot;
        s_pvideo_bytes = (size_t)bytes;
        s_pvideo_bank = bank;
        memcpy(s_pvideo_regs, regs, sizeof(s_pvideo_regs));
        presented = true;
        nv2a_hook_pvideo_consume(bank);
    }
    if (!presented && s_pvideo_source)
        pvideo_scanout(s_pvideo_regs, s_pvideo_source, s_pvideo_bytes, s_rgb,
                       s_fb_width, s_fb_height, s_pvideo_bank);
}

void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch)
{
    /* RECOMP_FB_VA pins the window to one guest address instead of following
     * whichever surface is being drawn into. A black window cannot distinguish
     * "the read path is broken" from "the title rendered black", and pointing
     * it at memory known to have content settles that. */
    const char *pin = getenv("RECOMP_FB_VA");

    s_fb_va = pin ? (uint32_t)strtoul(pin, NULL, 0) : fb_va;
    if (pitch)
        s_fb_pitch = pitch;
}

/* The pushbuffer executor tells the window the vertical AA scale. A full AA
 * disable also changes horizontal sampling to the logical 640-wide image,
 * even though the Xbox surface keeps its 1280-wide pitch. */
static uint32_t s_fb_aa_sx = 2;
static uint32_t s_fb_aa_sy = 1;
static float s_fb_render_scale = 1.0f;

void xbox_FramebufferWindowSetAA(uint32_t sy)
{
    const char *disable = getenv("RECOMP_DISABLE_AA");
    const char *scale = getenv("RECOMP_RENDER_SCALE");
    s_fb_aa_sx = disable && *disable && strcmp(disable, "0") != 0 ? 1 : 2;
    s_fb_aa_sy = sy ? sy : 1;
    s_fb_render_scale = scale && *scale ? (float)atof(scale) : 1.0f;
    if (s_fb_render_scale < 0.25f || s_fb_render_scale > 1.0f)
        s_fb_render_scale = 1.0f;
}

/* Display correction belongs to scanout. Lighting and post-processing passes
 * must keep sampling the unmodified guest render target. */
static void apply_display_gamma(uint32_t *pixels, uint32_t count)
{
    static int enabled = -1;
    static uint32_t table[3][256];
#ifdef FB_HAS_SIMD_GAMMA
    static enum GammaPath path;
    static uint8_t curve[256];
#endif
    if (enabled < 0) {
        const char *setting = getenv("RECOMP_DISPLAY_GAMMA");
        double gamma = setting ? atof(setting) : 1.0;
        enabled = gamma >= 0.5 && gamma <= 3.0 && gamma != 1.0;
        if (enabled) {
#ifdef FB_HAS_SIMD_GAMMA
            path = gamma_path();
#endif
            for (unsigned i = 0; i < 256; i++) {
                unsigned v = (unsigned)(255.0 * pow(i / 255.0, 1.0 / gamma) + 0.5);
                table[0][i] = v;
#ifdef FB_HAS_SIMD_GAMMA
                curve[i] = (uint8_t)v;
#endif
                table[1][i] = v << 8;
                table[2][i] = v << 16;
            }
        }
    }
    if (enabled) {
        uint32_t i = 0;
#ifdef FB_HAS_SIMD_GAMMA
        if (path == GAMMA_VBMI) {
            i = count & ~15u;
            gamma_vbmi(pixels, i, curve);
        } else if (path == GAMMA_AVX2) {
            i = count & ~7u;
            gamma_avx2(pixels, i, curve);
        }
#endif
        for (; i < count; i++) {
            uint32_t c = pixels[i];
            pixels[i] = (c & 0xff000000) | table[0][c & 255]
                      | table[1][(c >> 8) & 255] | table[2][(c >> 16) & 255];
        }
    }
}

void xbox_FramebufferPublishHostAt(const void *source, uint32_t pitch, uint32_t width, uint32_t height, uint64_t stamp)
{
    if (!s_fb_running || !s_host_configured || !source || !width || !height ||
        width > 8192 || height > 4096 || pitch < width * 4) return;
    size_t bytes = (size_t)width * height * 4;
    if (s_host_write.capacity < bytes) {
        uint32_t *larger = (uint32_t *)realloc(s_host_write.pixels, bytes);
        if (!larger) return;
        s_host_write.pixels = larger;
        s_host_write.capacity = bytes;
    }
    if (pitch == width * 4) memcpy(s_host_write.pixels, source, bytes);
    else for (uint32_t y = 0; y < height; ++y)
        memcpy(s_host_write.pixels + (size_t)y * width,
               (const uint8_t *)source + (size_t)y * pitch, width * 4);

    AcquireSRWLockExclusive(&s_present_lock);
    HostFrame spare = s_host_pending;
    s_host_pending = s_host_write;
    s_host_frame_pending = 1;
    s_host_write = spare;
    s_frame_width = width;
    s_frame_height = height;
#ifdef RECOMP_FRAME_INTERPOLATION
    s_pending_time = stamp;
#endif
    ++s_host_generation;
    ReleaseSRWLockExclusive(&s_present_lock);
    if (s_host_frame_ready) SetEvent(s_host_frame_ready);
}

void xbox_FramebufferPublishHost(const void *source, uint32_t pitch, uint32_t width, uint32_t height)
{
    xbox_FramebufferPublishHostAt(source,pitch,width,height,xbox_HostNowNs());
}

/* Called by the pushbuffer executor when the title flips. */
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch)
{
    const uint8_t *src;
    LONG next;
    uint32_t bpp, x, y;
    float sample_x = s_fb_render_scale * s_fb_aa_sx;
    float sample_y = s_fb_render_scale * s_fb_aa_sy;

    if (s_host_configured || !s_fb_running || !fb_va || !pitch)
        return;
    if (getenv("RECOMP_FB_VA"))
        return;                       /* pinned: leave the old path alone */
    AcquireSRWLockExclusive(&s_present_lock);
    next = (s_present_idx == 0) ? 1 : 0;
    if (!s_present[next]) {
        s_present[next] = (uint32_t *)calloc((size_t)s_fb_width * s_fb_height,
                                             4);
        if (!s_present[next]) {
            ReleaseSRWLockExclusive(&s_present_lock);
            fprintf(stderr, "  [FBWIN] cannot allocate a presentation frame\n");
            return;
        }
    }
    bpp = pitch / s_fb_width;
    src = (const uint8_t *)((uintptr_t)fb_va + xbox_GetMemoryOffset());
    for (y = 0; y < s_fb_height; y++) {
        const uint8_t *row = src + (size_t)(y * sample_y) * pitch;
        uint32_t *dst = s_present[next] + (size_t)y * s_fb_width;

        if (bpp == 4 && sample_x == 1.0f) {
            memcpy(dst, row, (size_t)s_fb_width * 4);
        } else if (bpp == 4 || bpp == 8) {
            const uint32_t *p = (const uint32_t *)row;
            for (x = 0; x < s_fb_width; x++)
                dst[x] = p[(uint32_t)(x * sample_x)];
        } else if (bpp == 2) {
            const uint16_t *p = (const uint16_t *)row;
            for (x = 0; x < s_fb_width; x++) {
                uint16_t v = p[(uint32_t)(x * sample_x)];
                uint32_t r = (uint32_t)((v >> 11) & 0x1F) * 255u / 31u;
                uint32_t g = (uint32_t)((v >>  5) & 0x3F) * 255u / 63u;
                uint32_t b = (uint32_t)( v        & 0x1F) * 255u / 31u;
                dst[x] = (r << 16) | (g << 8) | b;
            }
        } else {
            memset(dst, 0, (size_t)s_fb_width * 4);
        }
    }
    apply_display_gamma(s_present[next], s_fb_width * s_fb_height);
    s_present_idx = next;
    ReleaseSRWLockExclusive(&s_present_lock);
}

static int fb_copy_presented_frame(uint64_t *seen)
{
    int copied = 0;

    if (s_host_configured) {
        AcquireSRWLockExclusive(&s_present_lock);
        if (s_host_frame_pending) {
            s_host_frame_pending = 0;
            HostFrame previous = {s_rgb, s_rgb_capacity};
            s_rgb = s_host_pending.pixels;
            s_rgb_capacity = s_host_pending.capacity;
            s_host_pending = previous;
            s_host_width = s_frame_width;
            s_host_height = s_frame_height;
#ifdef RECOMP_FRAME_INTERPOLATION
            s_display_time = s_pending_time;
#endif
            *seen = s_host_generation;
            copied = 1;
        }
        ReleaseSRWLockExclusive(&s_present_lock);
        return copied;
    }
    AcquireSRWLockShared(&s_present_lock);
    if (s_present_idx >= 0) {
        memcpy(s_rgb, s_present[s_present_idx],
               (size_t)output_width() * output_height() * 4);
        copied = 1;
    }
    ReleaseSRWLockShared(&s_present_lock);
    return copied;
}

/* Title bar, the way ps3recomp's window shows it. Written by the flip,
 * read once a second by the window thread; a torn read shows one stale
 * number for a second, which nobody can tell apart from a real one. */
static wchar_t       s_title[48] = L"Xbox Recomp";
static volatile LONG s_flips;
static volatile LONG s_frame_draws;

void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars)
{
    int i;
    for (i = 0; i < max_chars && i < 47 && name[i]; i++)
        s_title[i] = (wchar_t)name[i];
    if (i)
        s_title[i] = 0;
}

void xbox_FramebufferWindowFrameStats(uint32_t draws)
{
    InterlockedIncrement(&s_flips);
    InterlockedExchange(&s_frame_draws, (LONG)draws);
}

static volatile LONG s_preferred_mode = -1;
static int s_window_mode = FB_WINDOWED, s_last_monitor_mode = FB_BORDERLESS;
static int s_recheck_exclusive;
static WINDOWPLACEMENT s_window_placement = {sizeof(WINDOWPLACEMENT)};
static LONG_PTR s_framed_style;
static void (*s_mode_listener)(int);

void xbox_FramebufferConfigureWindowMode(int initial, void (*changed)(int))
{
    s_mode_listener = changed;
    if (initial >= FB_WINDOWED && initial <= FB_FULLSCREEN)
        InterlockedExchange(&s_preferred_mode, initial);
}

int xbox_FramebufferWindowMode(void)
{
    LONG mode = InterlockedCompareExchange(&s_preferred_mode, 0, 0);
    if (mode >= 0) return mode;
    const char *fs = getenv("RECOMP_FULLSCREEN");
    return fs && *fs && *fs != '0' ? FB_BORDERLESS : FB_WINDOWED;
}

void xbox_FramebufferRequestWindowMode(int mode)
{
    if (mode < FB_WINDOWED || mode > FB_FULLSCREEN) return;
    InterlockedExchange(&s_preferred_mode, mode);
    if (s_host_frame_ready) SetEvent(s_host_frame_ready);
}

static int fb_apply_window_mode(HWND h)
{
    const int wanted = xbox_FramebufferWindowMode();
    const int check_exclusive = s_recheck_exclusive && wanted == FB_FULLSCREEN &&
                                GetForegroundWindow() == h && !IsIconic(h);
    s_recheck_exclusive = 0;
    if (wanted == s_window_mode && (!check_exclusive || gpu_present_is_exclusive())) return 0;
    int applied = wanted;
    if (s_window_mode == FB_FULLSCREEN && wanted != FB_FULLSCREEN && !gpu_present_set_exclusive(0)) {
        applied = FB_FULLSCREEN;
    } else if (wanted == FB_WINDOWED) {
        SetWindowLongPtrA(h, GWL_STYLE, s_framed_style);
        SetWindowPos(h,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        SetWindowPlacement(h,&s_window_placement);
    } else {
        MONITORINFO mi = {sizeof mi};
        if (!GetMonitorInfoA(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST), &mi)) {
            applied = s_window_mode;
        } else {
            if (s_window_mode == FB_WINDOWED) {
                GetWindowPlacement(h,&s_window_placement);
                if (IsZoomed(h)) ShowWindow(h,SW_RESTORE);
                s_framed_style = GetWindowLongPtrA(h,GWL_STYLE);
            }
            SetWindowLongPtrA(h,GWL_STYLE,(s_framed_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
            SetWindowPos(h,HWND_TOP,mi.rcMonitor.left,mi.rcMonitor.top,
                         mi.rcMonitor.right-mi.rcMonitor.left,mi.rcMonitor.bottom-mi.rcMonitor.top,
                         SWP_FRAMECHANGED|SWP_SHOWWINDOW|SWP_NOACTIVATE);
            if (wanted == FB_FULLSCREEN) {
                /* DXGI grants exclusive ownership only to a foreground
                 * window. Keep the preference through Alt+Tab and startup
                 * in the background; activation completes the transition. */
                if (!gpu_present_active()) applied = FB_BORDERLESS;
                else if (GetForegroundWindow()==h && !IsIconic(h) && !gpu_present_set_exclusive(1) &&
                         GetForegroundWindow()==h && !IsIconic(h)) applied = FB_BORDERLESS;
            }
            s_last_monitor_mode = applied;
        }
    }
    s_window_mode = applied;
    /* A newer request may have arrived while DXGI was switching. */
    if (InterlockedCompareExchange(&s_preferred_mode,applied,wanted) == wanted && s_mode_listener)
        s_mode_listener(applied);
    static const char *const names[] = {"Windowed","Borderless","Fullscreen"};
    fprintf(stderr,"  [FBWIN] Window mode: %s (DXGI exclusive=%d)\n",names[applied],gpu_present_is_exclusive());
#ifdef RECOMP_FRAME_INTERPOLATION
    frame_interpolation_reset();
#endif
    return 1;
}

/* Win32 owns the cursor on the window thread. Refresh it on device switches
 * even when the pointer is stationary. The caption, borders and desktop keep
 * their normal cursor handling. */
static void fb_release_mouse(HWND h)
{
    if (s_mouse_clipped) {
        s_mouse_clipped = FALSE;
        ClipCursor(NULL);
        if (GetForegroundWindow() == h) SetCursorPos(s_mouse_restore.x, s_mouse_restore.y);
        SetCursor(LoadCursorA(NULL,IDC_ARROW));
    }
    InterlockedExchange(&s_mouse_dx, 0);
    InterlockedExchange(&s_mouse_dy, 0);
    InterlockedExchange(&s_mouse_wheel, 0);
}

static void fb_update_client_cursor(HWND h)
{
    static int previous = -1;
    const BOOL focused = GetForegroundWindow()==h && GetFocus()==h && !IsIconic(h);
    const BOOL pad = InterlockedCompareExchange(&s_controller_cursor,0,0) != 0;
    if (focused && s_look_requested && !pad) {
        RECT r;
        if (GetClientRect(h,&r) && r.right>1 && r.bottom>1) {
            POINT center = { r.right/2, r.bottom/2 };
            ClientToScreen(h,&center);
            if (!s_mouse_clipped || center.x!=s_mouse_center.x || center.y!=s_mouse_center.y) {
                if (!s_mouse_clipped) GetCursorPos(&s_mouse_restore);
                s_mouse_center=center;
                if (s_mouse_raw) {
                    r.left=center.x; r.top=center.y;
                    r.right=center.x+1; r.bottom=center.y+1;
                } else {
                    MapWindowPoints(h,NULL,(POINT *)&r,2);
                }
                s_mouse_clipped=ClipCursor(&r);
                if (s_mouse_clipped) SetCursorPos(center.x,center.y);
            }
        }
    } else if (s_mouse_clipped) fb_release_mouse(h);
    const int hide = (pad || s_mouse_clipped) && focused;
    if (previous == hide) return;
    previous = hide;
    POINT p;
    RECT client;
    if (!GetCursorPos(&p)) return;
    const HWND under = WindowFromPoint(p);
    if ((under == h || IsChild(h,under)) && ScreenToClient(h,&p) &&
        GetClientRect(h,&client) && PtInRect(&client,p))
        SetCursor(hide ? NULL : LoadCursorA(NULL,IDC_ARROW));
}
static LRESULT CALLBACK fb_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static POINT last_mouse, menu_mouse;
    static BOOL have_mouse;
    static BOOL app_active, minimized;
    static int reported_focus = -1;
    static BOOL sizing;
    if (m == WM_CREATE) {
        /* Foreground only. Keep normal mouse messages for buttons and menus.
         * Never take over the optional standalone raw input adapter. */
        const char *legacy = getenv("RECOMP_MKB");
        const char *keyboard = getenv("RECOMP_KEYBOARD");
        if (keyboard && *keyboard && *keyboard!='0' && (!legacy || *legacy!='1')) {
            RAWINPUTDEVICE device = { 1, 2, 0, h };
            s_mouse_raw=RegisterRawInputDevices(&device,1,sizeof device);
        }
    }
    if (m == WM_INPUT) {
        if (s_look_requested && GET_RAWINPUT_CODE_WPARAM(w)==RIM_INPUT &&
            GetForegroundWindow()==h && GetFocus()==h) {
            RAWINPUT raw;
            UINT size=sizeof raw;
            if (GetRawInputData((HRAWINPUT)l,RID_INPUT,&raw,&size,sizeof(RAWINPUTHEADER))==sizeof raw &&
                raw.header.dwType==RIM_TYPEMOUSE) {
                const RAWMOUSE *mouse=&raw.data.mouse;
                if (mouse->usFlags & MOUSE_MOVE_ABSOLUTE) {
                    /* Remote desktops and some tablets report only positions. */
                    if (s_mouse_raw) { s_mouse_raw=FALSE; fb_release_mouse(h); }
                } else if (s_mouse_raw && (mouse->lLastX || mouse->lLastY)) {
                    InterlockedExchangeAdd(&s_mouse_dx,mouse->lLastX);
                    InterlockedExchangeAdd(&s_mouse_dy,mouse->lLastY);
                    InterlockedIncrement(&s_desktop_input);
                    xbox_FramebufferControllerCursor(0);
                }
            }
        }
        return DefWindowProcA(h,m,w,l);
    }
    if (m==WM_KILLFOCUS || (m==WM_ACTIVATEAPP && !w) || (m==WM_SIZE && w==SIZE_MINIMIZED) ||
        m==WM_CLOSE || m==WM_DESTROY || m==WM_ENTERSIZEMOVE) {
        fb_release_mouse(h);
        have_mouse=FALSE;
    }
    if (m==WM_MOUSEACTIVATE && s_look_requested && LOWORD(l)==HTCLIENT)
        return MA_ACTIVATEANDEAT; /* Clicking back into the game must not fire. */
    /* Consume before both the text-entry queue and the virtual gamepad. */
    if (s_launcher_listener && w == VK_F1 && (m == WM_KEYDOWN || m == WM_KEYUP)) {
        if (m == WM_KEYDOWN && !(l & (1u << 30))) {
            fb_release_mouse(h);
            s_launcher_listener(h, 0);
        }
        return 0;
    }
    if (m == FB_PAD_LAUNCHER) {
        if (app_active && !minimized && s_launcher_listener) s_launcher_listener(h, (int)w);
        return 0;
    }
    if (s_options_saved && m == s_options_saved && s_launcher && (HWND)w == s_launcher) {
        InterlockedExchange(&s_options_changed, 1);
        return 0;
    }
    if (m == WM_SETFOCUS || (m == WM_ACTIVATEAPP && w) ||
        (m == WM_SIZE && w == SIZE_RESTORED && IsWindowVisible(h)))
        s_recheck_exclusive = 1;
    if (m == WM_ENTERSIZEMOVE) sizing = TRUE;
    if (m == WM_EXITSIZEMOVE || (m == WM_SIZE && !sizing && w != SIZE_MINIMIZED)) {
        RECT client;
        sizing = FALSE;
        if (GetClientRect(h,&client) && client.right > 0 && client.bottom > 0)
            InterlockedExchange(&s_client_extent,MAKELONG(client.right,client.bottom));
    }
    if (s_focus_listener && (m == WM_ACTIVATEAPP || m == WM_SIZE)) {
        if (m == WM_ACTIVATEAPP) app_active = w != 0;
        else minimized = w == SIZE_MINIMIZED;
        int focused = app_active && !minimized;
        if (focused != reported_focus) {
            reported_focus = focused;
            InterlockedExchangePointer(&s_launcher_target, focused && s_launcher ? h : NULL);
            s_focus_listener(focused);
        }
    }
    if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT && GetForegroundWindow() == h &&
        (s_mouse_clipped || InterlockedCompareExchange(&s_controller_cursor,0,0))) {
        SetCursor(NULL);
        return TRUE;
    }
    if (m == WM_MOUSEMOVE && GetForegroundWindow() == h) {
        POINT point = {(short)LOWORD(l), (short)HIWORD(l)};
        if (s_mouse_clipped) {
            have_mouse=FALSE;
            if (!s_mouse_raw && s_look_requested) {
                POINT current;
                if (GetCursorPos(&current) && (current.x!=s_mouse_center.x || current.y!=s_mouse_center.y)) {
                    InterlockedExchangeAdd(&s_mouse_dx,current.x-s_mouse_center.x);
                    InterlockedExchangeAdd(&s_mouse_dy,current.y-s_mouse_center.y);
                    SetCursorPos(s_mouse_center.x,s_mouse_center.y);
                    InterlockedIncrement(&s_desktop_input);
                }
            }
            return 0;
        }
        if (have_mouse && (abs(point.x-last_mouse.x) >= 3 || abs(point.y-last_mouse.y) >= 3)) {
            InterlockedIncrement(&s_desktop_input);
            xbox_FramebufferControllerCursor(0);
            last_mouse = point;
        }
        /* Windows can post WM_MOUSEMOVE over an idle pointer. Consume real
         * movement once so keyboard and pad navigation keep their selection. */
        if (!s_look_requested && !s_controller_cursor && !s_movie_visible && point.x>=0 && point.y>=0 &&
            (!have_mouse || point.x!=menu_mouse.x || point.y!=menu_mouse.y))
            InterlockedExchange(&s_menu_move,MAKELONG(point.x+1,point.y+1));
        menu_mouse=point;
        if (!have_mouse) last_mouse = point;
        have_mouse = TRUE;
    } else if (m == WM_KILLFOCUS || m == WM_SETFOCUS) {
        have_mouse = FALSE;
    } else if (((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && !(l & (1u << 30))) ||
               m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN ||
               m == WM_XBUTTONDOWN || m == WM_MOUSEWHEEL || m == WM_MOUSEHWHEEL) {
        InterlockedIncrement(&s_desktop_input);
        xbox_FramebufferControllerCursor(0);
        if (m != WM_MOUSEWHEEL && m != WM_MOUSEHWHEEL)
            InterlockedIncrement(&s_desktop_buttons);
    }
    /* First press only (bit 30: the key was already down), and with Alt held
     * (bit 29) for Enter; neither reaches the key table. */
    if ((m == WM_SYSKEYDOWN && w == VK_RETURN && (l & (1 << 29)) && !(l & (1 << 30)))
        || (m == WM_KEYDOWN && w == VK_F11 && !(l & (1 << 30)))) {
        xbox_FramebufferRequestWindowMode(xbox_FramebufferWindowMode() == FB_WINDOWED ? s_last_monitor_mode : FB_WINDOWED);
        return 0;
    }
    if (m == WM_SYSKEYDOWN && w == VK_RETURN)
        return 0;                       /* auto-repeat of Alt+Enter */
    switch (m) {
    case WM_MOUSEWHEEL:
        if (GetForegroundWindow()==h) InterlockedExchangeAdd(&s_mouse_wheel,GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_CLOSE:
    case WM_DESTROY:
        InterlockedExchangePointer(&s_launcher_target, NULL);
        /* Closing the window ends the run. Only stopping this thread left
         * every other one running -- audio played on, and the process had
         * to be ended from Task Manager. The guest has no exit path of its
         * own to ask. TerminateProcess rather than ExitProcess: the guest
         * threads are still running, and ExitProcess's cleanup can wait on
         * a lock one of them held. The exit hook does the reporting that
         * would otherwise be skipped. RECOMP_CLOSE_KEEPS_RUNNING=1 only
         * closes the window, as before. */
        InterlockedExchange(&s_fb_running, 0);
        if (m == WM_CLOSE && s_window_mode == FB_FULLSCREEN) gpu_present_set_exclusive(0);
        if (!getenv("RECOMP_CLOSE_KEEPS_RUNNING")) {
            fprintf(stderr, "  [FBWIN] window closed: exiting\n");
            recomp_exit_hook_run("window");
            fflush(stdout);
            fflush(stderr);
            TerminateProcess(GetCurrentProcess(), 0);
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (m==WM_KEYDOWN && w<256 && !(l & (1u<<30)) && !xbox_FramebufferKeyDown(VK_MENU)) {
            InterlockedExchange(&s_menu_move,0);
            fb_queue_menu_key((unsigned)w,xbox_FramebufferKeyDown(VK_CONTROL));
        }
        xbox_InputKeySet((int)w, 1);
        /* A Shift, Ctrl or Alt is also its side's key, for bindings to
         * "lshift" and the like; wParam stays the either-side one. */
        {
            int side = xbox_InputWin32SideVk((int)w, (uint32_t)l);
            if (side)
                xbox_InputKeySet(side, 1);
        }
        /* RECOMP_KEY_TRACE: each key as it arrives, edge-triggered.
         *
         * The obvious diagnostic -- sampling which keys are held, once a
         * second, from the input path -- cannot tell a key that was never
         * pressed from one that was tapped: a 100 ms press is caught about
         * one time in ten. That ambiguity is expensive when the only way
         * to test is to ask someone to press a key and describe what
         * happened. This answers "did it arrive" on its own. */
        if (getenv("RECOMP_KEY_TRACE")) {
            static unsigned n;
            if (n++ < 40) {
                fprintf(stderr, "  [KEY] down vk=0x%02X\n", (unsigned)w);
                fflush(stderr);
            }
        }
        /* System keys still go to Windows, or Alt+F4 stops closing us. */
        return m == WM_SYSKEYDOWN ? DefWindowProcA(h, m, w, l) : 0;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        xbox_InputKeySet((int)w, 0);
        {
            int side = xbox_InputWin32SideVk((int)w, (uint32_t)l);
            if (side)
                xbox_InputKeySet(side, 0);
            /* With both Shifts down Windows sends one key-up, for the
             * last released, so the other side would stay held. Autorepeat
             * sets a Shift still down again. */
            if (w == VK_SHIFT) {
                xbox_InputKeySet(VK_LSHIFT, 0);
                xbox_InputKeySet(VK_RSHIFT, 0);
            }
        }
        return m == WM_SYSKEYUP ? DefWindowProcA(h, m, w, l) : 0;

    /* Mouse buttons go in the same table, for bindings that name them.
     * Capturing the mouse while one is down delivers its release even
     * outside the window. */
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        {
            int down = 0;
            int vk = xbox_InputWin32MouseVk(m, (uint32_t)w, &down);
            if (m == WM_LBUTTONDOWN && !s_look_requested && !s_mouse_clipped && !s_movie_visible) {
                int x = (short)LOWORD(l), y = (short)HIWORD(l);
                if (x >= 0 && y >= 0)
                    InterlockedExchange(&s_left_click, MAKELONG(x + 1, y + 1));
            }
            if (down && vk && vk!=VK_LBUTTON) fb_queue_menu_key(vk,1);
            if (vk)
                xbox_InputKeySet(vk, down);
            if (down)
                SetCapture(h);
            else if (!(w & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)))
                ReleaseCapture();
        }
        return m == WM_XBUTTONDOWN || m == WM_XBUTTONUP ? TRUE : 0;

    /* Alt-tabbing away with a key held would leave it held for ever. */
    case WM_KILLFOCUS:
        InterlockedExchange(&s_left_click, 0);
        InterlockedExchange(&s_menu_move, 0);
        AcquireSRWLockExclusive(&menu_lock);
        menu_read=menu_write=0;
        if (menu_listening==XBOX_MENU_KEYS_BINDINGS) menu_keys[menu_write++]=VK_CANCEL;
        ReleaseSRWLockExclusive(&menu_lock);
        xbox_InputKeysClear();
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

/* The display formats an Xbox front buffer is actually set to. The pitch says
 * how wide a row is in bytes, so pitch/width gives the pixel size; the exact
 * component layout only matters for 16-bit, where 5:6:5 and 1:5:5:5 differ. */
static void fb_convert(const uint8_t *src, uint32_t bpp)
{
    uint32_t x, y;
    float sample_x = s_fb_render_scale * s_fb_aa_sx;
    float sample_y = s_fb_render_scale * s_fb_aa_sy;

    for (y = 0; y < s_fb_height; y++) {
        const uint8_t *row = src + (size_t)(y * sample_y) * s_fb_pitch;
        uint32_t *dst = s_rgb + (size_t)y * s_fb_width;

        if (bpp == 4 && sample_x == 1.0f) {
            memcpy(dst, row, (size_t)s_fb_width * 4);
        } else if (bpp == 4 || bpp == 8) {
            const uint32_t *p = (const uint32_t *)row;
            for (x = 0; x < s_fb_width; x++)
                dst[x] = p[(uint32_t)(x * sample_x)];
        } else if (bpp == 2) {
            const uint16_t *p = (const uint16_t *)row;
            for (x = 0; x < s_fb_width; x++) {
                uint16_t v = p[(uint32_t)(x * sample_x)];
                uint32_t r = (uint32_t)((v >> 11) & 0x1F) * 255u / 31u;
                uint32_t g = (uint32_t)((v >>  5) & 0x3F) * 255u / 63u;
                uint32_t b = (uint32_t)( v        & 0x1F) * 255u / 31u;
                dst[x] = (r << 16) | (g << 8) | b;
            }
        } else {
            memset(dst, 0, (size_t)s_fb_width * 4);
        }
    }
}

/* Write what the window is currently showing to a 24-bit BMP.
 *
 * A black window is ambiguous: it means either that the read path is wrong or
 * that the title really did render black. Dumping the same converted pixels
 * the window draws settles which, and does it without a screenshot. */
int xbox_FramebufferDumpBmp(const char *path)
{
    FILE *f;
    const uint32_t w_out = output_width(), h_out = output_height();
    uint32_t row = ((w_out * 3u) + 3u) & ~3u;
    uint32_t img = row * h_out, total = 54u + img, y, x;
    uint8_t hdr[54], *line;

    if (!s_rgb || !s_fb_va)
        return -1;
    f = fopen(path, "wb");
    if (!f)
        return -1;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(hdr + 2, &total, 4);
    hdr[10] = 54; hdr[14] = 40;
    memcpy(hdr + 18, &w_out, 4);
    memcpy(hdr + 22, &h_out, 4);
    hdr[26] = 1; hdr[28] = 24;
    memcpy(hdr + 34, &img, 4);
    fwrite(hdr, 1, sizeof(hdr), f);

    line = (uint8_t *)calloc(1, row);
    for (y = 0; y < h_out; y++) {
        const uint32_t *src = s_rgb + (size_t)(h_out - 1 - y) * w_out;
        for (x = 0; x < w_out; x++) {
            line[x * 3 + 0] = (uint8_t)(src[x] & 0xFF);
            line[x * 3 + 1] = (uint8_t)((src[x] >> 8) & 0xFF);
            line[x * 3 + 2] = (uint8_t)((src[x] >> 16) & 0xFF);
        }
        fwrite(line, 1, row, f);
    }
    free(line);
    fclose(f);
    fprintf(stderr, "  [FBWIN] wrote %s (%ux%u from 0x%08X)\n",
            path, w_out, h_out, s_fb_va);
    return 0;
}

/* GDI: the frame letterboxed into the client area, like the D3D11
 * presenter; the borders are cleared when the size changes. */
static void gdi_blit(HWND hwnd, HDC hdc, const BITMAPINFO *bi, const uint32_t *pixels,
                     unsigned aspect_w, unsigned aspect_h)
{
    static LONG lw, lh;
    static unsigned last_aspect_w, last_aspect_h;
    RECT c;
    LONG cw, ch, w, h;
    GetClientRect(hwnd, &c);
    cw = c.right - c.left; ch = c.bottom - c.top;
    if (cw <= 0 || ch <= 0)
        return;
    if (cw != lw || ch != lh || aspect_w != last_aspect_w || aspect_h != last_aspect_h) {
        FillRect(hdc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
        lw = cw; lh = ch;
        last_aspect_w = aspect_w; last_aspect_h = aspect_h;
    }
    if ((long long)cw * aspect_h <= (long long)ch * aspect_w) {
        w = cw; h = (LONG)((long long)cw * aspect_h / aspect_w);
    } else {
        h = ch; w = (LONG)((long long)ch * aspect_w / aspect_h);
    }
    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, NULL);     /* HALFTONE wants it after the mode */
    StretchDIBits(hdc, (cw - w) / 2, (ch - h) / 2, w, h,
                  0, 0, bi->bmiHeader.biWidth, -bi->bmiHeader.biHeight,
                  pixels, bi, DIB_RGB_COLORS, SRCCOPY);
}

/* The converted frame in s_rgb, on screen: D3D11 when it is up (which waits
 * for vsync, so returns 1 when the loop is already paced), else GDI. */
static int fb_show(HWND hwnd, HDC hdc, const BITMAPINFO *bi)
{
    if (gpu_present_active())
        return gpu_present_frame(s_rgb, output_width(), output_height());
    gdi_blit(hwnd, hdc, bi, s_rgb, output_width(), output_height());
    return 0;
}

static DWORD WINAPI fb_thread(LPVOID unused)
{
    HWND hwnd;
    HDC hdc;
    BITMAPINFO bi;
    RECT r;
    int fb_pinned;
    const char *caption = getenv("RECOMP_WINDOW_TITLE");
    const char *stats = getenv("RECOMP_WINDOW_STATS");
    const int fixed_caption = caption && *caption;
    const int show_stats = stats ? atoi(stats) != 0 : !fixed_caption;

    (void)unused;

    {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = fb_wndproc;
        wc.hInstance     = GetModuleHandleA(NULL);
        wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = "XboxRecompFramebuffer";
        RegisterClassA(&wc);
    }
    {
        /* An explicit scale retains the integer-sized preview. Otherwise
         * open a large, centered window inside the desktop work area. */
        const char *e = getenv("RECOMP_WINDOW_SCALE");
        int scale = e ? atoi(e) : 2;
        RECT work;
        if (scale < 1 || scale > 8)
            scale = 2;
        if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) {
            work.left = work.top = 0; work.right = 1920; work.bottom = 1080;
        }
        if (!e || !*e) {
            LONG aw = s_host_width ? s_host_width : s_fb_width;
            LONG ah = s_host_height ? s_host_height : s_fb_height;
            LONG height = (work.bottom - work.top)*9/10;
            LONG width = (work.right - work.left)*9/10;
            r.left = r.top = 0;
            r.bottom = min(height,MulDiv(width,ah,aw));
            r.right = MulDiv(r.bottom,aw,ah);
            AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
        } else for (;; scale--) {
            r.left = 0; r.top = 0;
            r.bottom = (LONG)s_fb_height * scale;
            r.right = s_host_width && s_host_height ? MulDiv(r.bottom,s_host_width,s_host_height) : (LONG)s_fb_width * scale;
            AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
            if (scale <= 1 || (r.right - r.left <= work.right - work.left
                               && r.bottom - r.top <= work.bottom - work.top))
                break;
        }
        hwnd = CreateWindowExA(0, "XboxRecompFramebuffer", fixed_caption ? caption : "Xbox Recomp - Framebuffer",
                               WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
                               work.left + ((work.right - work.left) - (r.right - r.left)) / 2,
                               work.top + ((work.bottom - work.top) - (r.bottom - r.top)) / 2,
                               r.right - r.left, r.bottom - r.top,
                               NULL, NULL, GetModuleHandleA(NULL), NULL);
    }
    if (!hwnd) {
        InterlockedExchange(&s_fb_running, 0);
        return 0;
    }
    hdc = GetDC(hwnd);

    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth       = (LONG)output_width();
    bi.bmiHeader.biHeight      = -(LONG)output_height();   /* top-down */
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    s_rgb = (uint32_t *)calloc((size_t)output_width() * output_height(), 4);
    s_rgb_capacity = s_rgb ? (size_t)output_width() * output_height() * 4 : 0;
    /* A window pinned to one address shows that memory and nothing else. */
    fb_pinned = getenv("RECOMP_FB_VA") != NULL;

    fprintf(stderr, "  [FBWIN] framebuffer window open (%ux%u)\n",
            output_width(), output_height());
    if (gpu_present_enabled())
        gpu_present_init(hwnd, output_width(), output_height());
    fb_apply_window_mode(hwnd);

    uint64_t seen_frame = 0;
    while (InterlockedCompareExchange(&s_fb_running, 1, 1)) {
        MSG msg;
        int paced = 0;
        int repaint = 0;
#ifdef RECOMP_FRAME_INTERPOLATION
        int timed = s_host_configured && frame_interpolation_rate() && gpu_present_active() && !IsIconic(hwnd);
        if (!timed) frame_interpolation_reset();
#endif
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_PAINT || msg.message == WM_SIZE) repaint = 1;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (fb_apply_window_mode(hwnd)) repaint = 1;
        fb_update_client_cursor(hwnd);
        if (InterlockedCompareExchange(&s_movie_visible, 0, 0)) {
#ifdef RECOMP_FRAME_INTERPOLATION
            frame_interpolation_reset();
#endif
            AcquireSRWLockExclusive(&s_movie_lock);
            if (s_movie_dirty || repaint) {
                if (!s_movie_w) {
                    /* Do not leave a gameplay HUD on screen while the codec opens. */
                    static const uint32_t black;
                    if (gpu_present_active()) gpu_present_frame_aspect(&black,1,1,1,1);
                    else {
                        RECT client;
                        GetClientRect(hwnd,&client);
                        FillRect(hdc,&client,(HBRUSH)GetStockObject(BLACK_BRUSH));
                    }
                } else if (gpu_present_active()) {
                    gpu_present_frame_aspect(s_movie_frame.pixels, s_movie_w, s_movie_h,
                                             s_movie_aspect_w, s_movie_aspect_h);
                } else {
                    BITMAPINFO movie_bi = bi;
                    movie_bi.bmiHeader.biWidth = (LONG)s_movie_w;
                    movie_bi.bmiHeader.biHeight = -(LONG)s_movie_h;
                    gdi_blit(hwnd, hdc, &movie_bi, s_movie_frame.pixels, s_movie_aspect_w, s_movie_aspect_h);
                }
                s_movie_dirty = 0;
            }
            ReleaseSRWLockExclusive(&s_movie_lock);
            MsgWaitForMultipleObjects(s_host_frame_ready ? 1 : 0, &s_host_frame_ready, FALSE,
                                      s_host_frame_ready ? 100 : 16, QS_ALLINPUT);
            continue;
        }
        if ((s_rgb || s_host_configured) && fb_copy_presented_frame(&seen_frame)) {
            bi.bmiHeader.biWidth = (LONG)output_width();
            bi.bmiHeader.biHeight = -(LONG)output_height();
            /* A finished frame, owned by the window until its next flip, so
             * the dump path and GDI see one consistent image even if the
             * next flip lands mid-blit. */
            if (s_host_width)
                apply_display_gamma(s_rgb, output_width() * output_height());
            else if (!fb_pinned)
                fb_overlay();
            if (s_title_overlay) s_title_overlay(s_rgb, output_width(), output_height());
#ifdef RECOMP_FRAME_INTERPOLATION
            if (timed && !gpu_present_stage_game_frame(s_rgb, output_width(), output_height(), s_display_time)) {
                frame_interpolation_reset();
                timed = 0;
            }
            if (!timed)
#endif
            paced = fb_show(hwnd, hdc, &bi);
        } else if (s_host_width && seen_frame && repaint) {
#ifdef RECOMP_FRAME_INTERPOLATION
            if (!timed)
#endif
            paced = fb_show(hwnd, hdc, &bi);
        } else if (!s_host_width && s_fb_va && s_fb_pitch && s_rgb) {
            /* No flip yet, or pinned with RECOMP_FB_VA: read guest memory as
             * before, which is also what a title that never flips needs. */
            const uint8_t *src =
                (const uint8_t *)((uintptr_t)s_fb_va + xbox_GetMemoryOffset());
            fb_convert(src, s_fb_pitch / s_fb_width);
            if (!fb_pinned && !s_host_width)
                fb_overlay();
            if (s_title_overlay) s_title_overlay(s_rgb, output_width(), output_height());
            paced = fb_show(hwnd, hdc, &bi);
        }
        {
            /* One dump a few seconds in, so the title has had time to render
             * something rather than catching the first blank frame.
             *
             * RECOMP_FB_WINDOW_DUMP_EVERY=<frames> dumps repeatedly instead.
             * This window follows the address AvSetDisplayMode gave, which is
             * what the CRTC scans and therefore what a person sees; the
             * pushbuffer executor's own dump follows its draw surface. With
             * double buffering those are different buffers, and measuring
             * progress from the executor's dump reports a blank screen while
             * the window is showing the title's logo. Ask the window. */
            const char *dump = getenv("RECOMP_FB_DUMP");
            const char *every = getenv("RECOMP_FB_WINDOW_DUMP_EVERY");
            static int frames;
            int period = every ? atoi(every) : 0;
            frames++;
            if (dump && period > 0) {
                if (frames % period == 0)
                    xbox_FramebufferDumpBmp(dump);
            } else if (dump && frames == 600) {
                xbox_FramebufferDumpBmp(dump);
            }
        }
        if (show_stats) {
            static DWORD t0;
            static LONG f0;
            DWORD now = GetTickCount();
            if (now - t0 >= 1000) {
                LONG f = s_flips;
                wchar_t tb[128];
                _snwprintf(tb, 127, L"%ls | FPS: %.1f | draws: %ld", s_title,
                           t0 ? (f - f0) * 1000.0 / (now - t0) : 0.0,
                           (long)s_frame_draws);
                tb[127] = 0;
                SetWindowTextW(hwnd, tb);
                t0 = now; f0 = f;
            }
        }
#ifdef RECOMP_FRAME_INTERPOLATION
        if (timed) {
            if (frame_interpolation_due(xbox_HostNowNs(), repaint))
                gpu_present_timed_frame(output_width(), output_height());
            frame_interpolation_wait(s_host_frame_ready);
        } else
#endif
        if (s_host_frame_ready)
            MsgWaitForMultipleObjects(1, &s_host_frame_ready, FALSE, 100, QS_ALLINPUT);
        else if (!paced)
            Sleep(16);                  /* D3D11's Present waited for vsync */
    }

    gpu_present_shutdown();
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    free(s_rgb);
    s_rgb = NULL;
    free(s_pvideo_source);
    s_pvideo_source = NULL;
    return 0;
}

void xbox_FramebufferWindowStart(void)
{
    HANDLE th;

    if (!getenv("RECOMP_FB_WINDOW"))
        return;
    if (InterlockedCompareExchange(&s_fb_running, 1, 0) != 0)
        return;
    th = CreateThread(NULL, 0, fb_thread, NULL, 0, NULL);
    if (th)
        CloseHandle(th);
    else
        InterlockedExchange(&s_fb_running, 0);
}

#endif /* _WIN32: POSIX hosts get the SDL2 window in fb_present_sdl.c */

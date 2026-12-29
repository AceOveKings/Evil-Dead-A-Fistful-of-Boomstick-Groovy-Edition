#include "game_focus.h"
#include "frontend_settings.h"
#include "controller_rumble.h"
#include "game_audio_options.h"
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cwchar>
#include <mutex>

extern "C" {
#include "kernel/kernel.h"
#include "apu/apu_xaudio2.h"
void xbox_FramebufferSetFocusListener(void (*listener)(int));
void xbox_FramebufferSetLauncherListener(HWND launcher, void (*listener)(HWND, int));
}

namespace {
std::mutex focusLock;
std::condition_variable focusChanged;
bool foreground = true, playAudioAway = true, runGameAway = true;
HWND launcher = nullptr;
bool inLauncher = false;
std::atomic<bool> returning{false};
std::atomic<bool> paused{false};

void applyPolicy() {
    game_audio_focus_mute(!foreground && (inLauncher || !playAudioAway));
    // The new window takes focus before it acknowledges the handoff.
    // Keep presenting until the old window receives that acknowledgement.
    paused.store(!foreground && !recomp_cast_pending() && (inLauncher || !runGameAway));
    focusChanged.notify_all();
}

// The launcher passes its own window to this child, including for --play.
// Sample the output queue before losing focus pauses the simulation.
void openLauncher(HWND game, int padKind) {
    if (recomp_cast_pending()) return;
    DWORD pid=0;
    const UINT message=RegisterWindowMessageW(L"GroovyEdition.OpenLauncher");
    if (!launcher || !message || !GetWindowThreadProcessId(launcher,&pid)) return;
    const int queued=xa2_queued_samples();
    xbox_log(XBOX_LOG_INFO,"AUDIO","%s audio_ms=%d underruns=%u",
             padKind ? "L3+R3" : "F1",queued>0 ? queued/48 : 0,xa2_underruns());
    AllowSetForegroundWindow(pid);
    std::lock_guard<std::mutex> lock(focusLock);
    inLauncher=PostMessageW(launcher,message,reinterpret_cast<WPARAM>(game),padKind)!=0;
}

void onFocus(int active) {
    ed_rumble_block(ED_RUMBLE_FOCUS,!active);
    std::lock_guard<std::mutex> lock(focusLock);
    foreground = active != 0;
    if (foreground && inLauncher) {
        returning=true;
        inLauncher=false;
    }
    applyPolicy();
}
}

extern "C" void game_focus_init() {
    xbox_FramebufferSetFocusListener(onFocus);
    wchar_t value[32];
    const DWORD length=GetEnvironmentVariableW(L"BOOMSTICK_LAUNCHER_WINDOW",value,32);
    if (length && length<32) {
        wchar_t *end;
        auto handle=std::wcstoull(value,&end,10);
        if (!*end) launcher=reinterpret_cast<HWND>(handle);
    }
    xbox_FramebufferSetLauncherListener(launcher,openLauncher);
}

extern "C" int game_focus_returned() { return returning.exchange(false); }

extern "C" void game_focus_policy(int play_audio_away, int run_game_away) {
    std::lock_guard<std::mutex> lock(focusLock);
    playAudioAway = play_audio_away != 0;
    runGameAway = run_game_away != 0;
    applyPolicy();
}

extern "C" int game_focus_paused() { return paused.load(); }

// Wait only at a simulation frame boundary. The window, mixer and capture
// threads remain available, including while the window is minimized.
extern "C" int game_focus_wait() {
    if (!paused.load()) return 0;
    std::unique_lock<std::mutex> lock(focusLock);
    focusChanged.wait(lock, [] { return !paused.load(); });
    return 1;
}

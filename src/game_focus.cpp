#include "game_focus.h"
#include "controller_rumble.h"
#include "game_audio_options.h"
#include <atomic>
#include <condition_variable>
#include <mutex>

extern "C" void xbox_FramebufferSetFocusListener(void (*listener)(int));

namespace {
std::mutex focusLock;
std::condition_variable focusChanged;
bool foreground = true, playAudioAway = true, runGameAway = true;
std::atomic<bool> paused{false};

void applyPolicy() {
    game_audio_focus_mute(!foreground && !playAudioAway);
    paused.store(!foreground && !runGameAway);
    focusChanged.notify_all();
}

void onFocus(int active) {
    ed_rumble_block(ED_RUMBLE_FOCUS,!active);
    std::lock_guard<std::mutex> lock(focusLock);
    foreground = active != 0;
    applyPolicy();
}
}

extern "C" void game_focus_init() {
    xbox_FramebufferSetFocusListener(onFocus);
}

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

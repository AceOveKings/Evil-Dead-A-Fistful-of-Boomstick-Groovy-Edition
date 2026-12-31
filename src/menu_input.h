#pragma once
#include "input/xinput_xbox.h"

namespace controls {
// Stick latches belong to menu navigation, never to movement. A quick page
// can return directly to the world without changing the retail pause flag.
struct MenuStick {
    WORD direction = 0;
    bool waitForCenter = false;

    int route(int requested, bool resumed, bool overlay, bool inControl) {
        if (!resumed && (overlay || !inControl)) return requested;
        direction = 0;
        if (!overlay) waitForCenter = false;
        return 0;
    }
};

// Do not turn a held menu button into an attack. Once the overlay is
// gone, the player can move and look while releasing that button.
inline void consumeMenuInput(XBOX_GAMEPAD &pad, bool keepSticks) {
    if (!keepSticks) {
        pad = {};
        return;
    }
    pad.wButtons = 0;
    for (auto &pressure : pad.bAnalogButtons) pressure = 0;
}
}

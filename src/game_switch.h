#pragma once
#include <cstdint>
void game_switch_begin(float effectsVolume);
struct GameSwitchFrame {
    unsigned light=256, gain=256;
    bool waiting=false;
};
GameSwitchFrame game_switch_frame(uint32_t *pixels,int width,int height);

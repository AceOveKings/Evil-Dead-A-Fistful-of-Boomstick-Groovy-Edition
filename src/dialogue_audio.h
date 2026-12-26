#pragma once
#include <stdint.h>
void dialogue_audio_init();
#ifdef __cplusplus
extern "C" {
#endif
void dialogue_audio_end_cue(void);
void dialogue_audio_begin_cue(uint32_t guestName);
#ifdef __cplusplus
}
#endif
void dialogue_audio_tick(bool active,bool paused);
void dialogue_audio_route(unsigned slot,uint32_t event);
bool dialogue_audio_owns(unsigned slot);

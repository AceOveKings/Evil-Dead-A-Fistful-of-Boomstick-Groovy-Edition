#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void recomp_ash_voice_init(void);
int recomp_skip_civilian_call(uint32_t event, uint32_t actor);
void recomp_prepare_ashley_voice(void);
void recomp_ash_bank_loaded(uint32_t descriptors);
float recomp_ash_speech_level(void);
void recomp_animate_ash_mouth(void *vertices, unsigned count, int ashley, int paused);
void recomp_ash_voice_source(uint32_t channel);
void recomp_ash_voice_settings(uint32_t settings);
void recomp_ash_voice_route(uint32_t hardware_voice);
#ifdef __cplusplus
}
#endif

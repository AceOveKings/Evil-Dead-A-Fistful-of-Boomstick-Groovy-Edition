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
#include <memory>
struct DialoguePlayback;
using SpokenLine = std::shared_ptr<DialoguePlayback>;
SpokenLine dialogue_audio_select(uint32_t bankRecord, uint32_t event, uint32_t index);
void dialogue_audio_route(unsigned slot, uint32_t event, const SpokenLine &line);
void dialogue_audio_block(unsigned slot, uint32_t address, uint8_t *block);
#endif
void dialogue_audio_tick(bool active,bool paused,bool campaign);
bool dialogue_audio_scene();
bool dialogue_audio_owns(unsigned slot);

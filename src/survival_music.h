#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void survival_music_start(unsigned seed);
int survival_music_step(unsigned volume, int paused);
void survival_music_stop(void);
#ifdef __cplusplus
}
#endif

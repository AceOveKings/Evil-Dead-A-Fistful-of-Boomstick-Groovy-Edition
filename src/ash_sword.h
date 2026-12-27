#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void recomp_collect_sword_hands(uint32_t scene);
void recomp_sword_impact(uint32_t target, uint32_t attack);
int recomp_sword_draw(uint32_t record, int blade);
int recomp_sword_quiet_motor(void);
int recomp_sword_equipped(void);
int recomp_sword_sound(uint32_t bank, uint32_t event, uint32_t position);
#ifdef __cplusplus
}
#endif

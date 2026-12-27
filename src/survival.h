#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
void survival_init(const wchar_t *directory);
unsigned survival_count(void);
unsigned survival_selected(void);
const char *survival_name(unsigned index);
void survival_preview(unsigned index, char *out, size_t length);
void survival_cheat_preview(unsigned index, char *out, size_t length);
void survival_mark_cheats(void);
int survival_begin(unsigned index);
int survival_active(void);
int survival_skip_sound(uint32_t event);
void survival_map(void);
void survival_graphics(void *data, uint32_t bytes);
uint16_t survival_mission(void);
void survival_advance(uint32_t context);
int survival_reading(void);
int survival_hold(void);
int survival_strike(unsigned target, unsigned source, unsigned attack, int damage);
int survival_block_health(void);
float survival_fire_step(uint32_t actor,float step);
void survival_extra_shell(unsigned pool);
int survival_damage(int damage);
void survival_tick(float step, int assisted);
typedef struct SurvivalDrop {
    float x,y,z;
    unsigned item,quantity;
} SurvivalDrop;
enum { SURVIVAL_DROP_TICKS=20*30 };
void survival_arcade_tick(float step, int enabled);
void survival_scored_kill(uint32_t enemy);
void survival_drop_allocated(uint32_t slot, int custom);
int survival_is_drop(uint32_t slot);
float survival_move_scale(void);
int survival_take_drop(SurvivalDrop *out);
uint16_t survival_drop_age(uint32_t slot);
int survival_cast_boost(unsigned spell);
int survival_free_ammo(void);
void survival_hud(char *out, size_t length);
void survival_finish(int retired);
void survival_leave(void);
int survival_take_results(void);
void survival_caption(unsigned line, char *out, size_t length);
#ifdef __cplusplus
}
namespace survival {
constexpr unsigned killGoals[] = {25, 100, 250};
constexpr unsigned timeGoals[] = {300, 600, 900};
constexpr unsigned tier(unsigned value, const unsigned (&goals)[3]) {
    return (value>=goals[0])+(value>=goals[1])+(value>=goals[2]);
}
}
#endif

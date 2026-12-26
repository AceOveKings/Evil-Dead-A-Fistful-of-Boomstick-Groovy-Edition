#pragma once
#include <stdint.h>

/* The guest uses arcade slot zero for bookkeeping. Crystal Lake has its
 * own scenery, collision, spawn markers and mission. */
extern int recomp_jason_arcade;
int recomp_jason_available(void);
int recomp_jason_blade_ready(void);
int recomp_jason_silent_event(uint32_t event);
uint32_t recomp_jason_actor(void);
unsigned recomp_jason_live_visit(void);

void recomp_jason_reset(void);
void recomp_jason_prepare_opening(void);
void recomp_jason_start_opening(uint32_t player);
void recomp_jason_advance_clock(float step);
void recomp_jason_place_on_ice(uint32_t actor, uint32_t record);
int recomp_jason_resists_hit(uint32_t actor);
int recomp_jason_damage(uint32_t actor, uint32_t source, int damage, unsigned attack);
int recomp_jason_weapon_hit(uint32_t actor, uint32_t source, unsigned attack);
void recomp_jason_impale_step(uint32_t actor);
int crystal_lake_waypoint(float x, float z, float *dx, float *dz);
void recomp_jason_constrain_step(uint32_t actor);
int recomp_jason_tick(uint32_t actor, uint32_t record, unsigned *damage);
void recomp_jason_victim_transform(uint32_t player);
int recomp_jason_player_held(uint32_t player);
void recomp_jason_hit_reaction(uint32_t attacker, int lethal);

#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

// All run state and result captions belong to the game thread.
int boss_rush_request(void);
int boss_rush_active(void);
int boss_rush_clear(unsigned chapter);
typedef struct BossRushPickup {
    float x, y, z;
    unsigned item, quantity;
} BossRushPickup;
const BossRushPickup *boss_rush_pickups(unsigned *count);
unsigned boss_rush_drop_count(unsigned item);
void boss_rush_defeat(void);
int boss_rush_leave(void);
int boss_rush_damage(int damage);
void boss_rush_tick(float step, int controlled, int assisted, int health);

int boss_rush_take_results(void);
const char *boss_rush_title(void);
void boss_rush_caption(unsigned line, char *text, size_t length);

#ifdef __cplusplus
}
#endif

#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void achievements_init(const wchar_t *profile_directory);
void achievements_frame(void);
void achievements_save_loaded(void);
void achievements_shutdown(void);
void achievements_mark_assisted(void);
int achievements_assisted(void);
void achievements_level_begin(void);
void achievements_sample(const char *map, int health, unsigned max_health, float max_mana,
                         const uint32_t *weapons, const uint32_t *spells);
void achievements_player_hurt(void);
void achievements_campaign_clear(const char *map);
void achievements_arcade_clear(unsigned map, unsigned stage, uint32_t score, uint32_t a_threshold);
void achievements_crystal_lake_clear(void);
void achievements_survival(unsigned kills, unsigned seconds);
void achievements_boss_rush_clear(unsigned centiseconds, int unscathed);
#ifdef __cplusplus
}
#include "debug_menu.h"
#include <bitset>
#include <string>
namespace achievements {
constexpr unsigned count = 86;
struct Entry { std::wstring title, description; bool hidden=false; };
const Entry &entry(unsigned index);
std::bitset<count> unlocked();
struct CostumeProgress {
    std::bitset<ASH_COSTUME_COUNT> available;
    unsigned bestAreaClears = 0;
    unsigned areasCleared = 0;
    bool storyCleared = false;
};
CostumeProgress costumeProgress();
bool crownRevealPending();
void finishCrownReveal();
// Notification IDs below this value are entries in the achievement catalogue.
constexpr int firstCostumeNotice = count;
int notification(uint64_t now_ns);
}
#endif

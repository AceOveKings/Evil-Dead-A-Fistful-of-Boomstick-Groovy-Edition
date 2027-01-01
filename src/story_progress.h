#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { STORY_SAVE_CAPACITY = 0xf000 };
void story_init(const wchar_t *profile);
unsigned story_chapter_count(void);
const char *story_chapter_name(unsigned index);
void story_vessel_collected(unsigned item);
typedef struct StoryChapterProgress {
    char health[32], mana[32], chapter[32], total[32];
    const char *healthLocation, *manaLocation;
} StoryChapterProgress;
void story_chapter_progress(unsigned index, StoryChapterProgress *progress);
unsigned story_recovery_count(void);
const char *story_recovery_name(unsigned index);
const char *story_recovery_label(unsigned index);
int story_plus_available(void);
int story_request_plus(void);
// Nonzero only for the end of a New Game+ campaign.
int story_campaign_finished(void);
void story_seed_plus(void);
unsigned story_equipment_slot(unsigned id);
void story_label_save(char *name);
void story_label_slot(char *caption,const char *savedName);
void story_loadout_caption(char *text, size_t length);
void story_pack_plus(void *packet, unsigned size);
void story_unpack_plus(const void *packet);
unsigned story_quest_item(unsigned id);
int story_duplicate_weapon(unsigned id, unsigned quantity);
void story_weapon_upgraded(unsigned id);
void story_weapon_removed(unsigned id);
int story_duplicate_spell(unsigned id);
unsigned story_book_available(unsigned found);
int story_museum_available(void);
int story_museum_active(void);
int story_request_museum(void);
int story_request_chapter(unsigned index);
int story_request_recovery(unsigned index);
int story_begin_requested(void);
void story_level_started(void);
void story_world_restored(void);
int story_remember_entry(void *save);
int story_checkpoint_due(void);
void story_store_checkpoint(const void *save);
void story_manual_saved(void);
int story_can_retry(void);
void story_prepare_retry(void);
/* Consume flags double as the two physical hold targets. */
enum { STORY_INPUT_NORMAL=0, STORY_INPUT_CONSUME_START=1, STORY_INPUT_CONSUME_ACCEPT=2, STORY_INPUT_TRANSITION=4 };
int story_cutscene_input(unsigned held, int button_pressed);
int story_skipping(void);
void story_skip_finished(void);
unsigned story_scene_brightness(void);
typedef struct {
    const wchar_t *text;
    unsigned opacity; /* 0..256 */
    int progress;     /* 0..256 for a skip hold, -1 for a checkpoint */
    unsigned button;  /* active hold target, zero while showing both choices */
} StoryHudNotice;
StoryHudNotice story_hud_notice(void);

#ifdef __cplusplus
}
#endif

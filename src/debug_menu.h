#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
struct XBOX_INPUT_STATE;
void recomp_debug_init(const wchar_t *settings_directory);
void recomp_debug_open_map_page(void);
int recomp_reference_holds_world(void);
void recomp_debug_open_costumes(void);
void recomp_debug_open_achievements(void);
void recomp_debug_open_codes(void);
void recomp_debug_open_bindings(void);
void recomp_debug_input(struct XBOX_INPUT_STATE *state);
void recomp_debug_level_begin(void);
float recomp_debug_level_step(float step);
int recomp_test_ash_quip_pressed(void);
unsigned recomp_debug_cheats(void);
void recomp_debug_enable_video(int widescreen);
unsigned recomp_debug_frame_rate(void);
int recomp_interpolate_view(void);
int recomp_player_view_visible(void);
int recomp_debug_antialias(void);
unsigned recomp_texture_filtering(void);
int recomp_debug_reflections(void);
int recomp_enhanced_art(void);
int recomp_enhanced_lighting(void);
uint32_t recomp_debug_world_lens(uint32_t focal_bits, float unit, unsigned height);
typedef enum { ASH_ORIGINAL, ASH_MEDIEVAL, ASH_DEADITE, ASH_ASHLEY_K, ASH_CRYSTAL_LAKE, ASH_ELM_STREET, ASH_S_MART,
               ASH_THE_KING, ASH_PRESIDENTIAL, ASH_DOOM, ASH_ROYAL, ASH_COSTUME_COUNT } AshCostume;
int recomp_use_ashley_voice(AshCostume costume);
static inline int ashley_costume(AshCostume costume) {
    return costume == ASH_ASHLEY_K;
}
static inline int comic_prosthetic(AshCostume costume) {
    return costume == ASH_CRYSTAL_LAKE || costume == ASH_ELM_STREET;
}
/* The current wardrobe stores the original Ash head in group 19. */
static inline uint32_t ash_costume_groups(AshCostume outfit, unsigned groups, int enhanced) {
    const uint32_t stock_body = (1u << 0) | (1u << 1) | (1u << 3);
    const int comics = (groups >= 25 && groups <= 28) || groups == 32;
    const unsigned head = (groups == 20 || groups == 21 || comics) && !enhanced ? 19 : 2;
    switch (outfit) {
    case ASH_MEDIEVAL: return (1u << head) | (0x3fu << 4);
    case ASH_DEADITE: if (groups >= 14) return 0xfu << 10; break;
    case ASH_ASHLEY_K: if (groups >= 17) return (1u << 6) | (7u << 14); break;
    case ASH_CRYSTAL_LAKE:
    case ASH_ELM_STREET: {
        const unsigned trophy = outfit == ASH_CRYSTAL_LAKE ? 17 : 18;
        if (groups > trophy) return (1u << trophy) | (1u << head) |
            (comics ? (1u << 21) | (1u << (groups == 27 ? 25 : 24)) : stock_body);
        break;
    }
    case ASH_S_MART: if (groups == 21 || comics) return (1u << (groups == 26 || groups == 28 || groups == 32 ? 25u : head)) | (1u << 20); break;
    case ASH_THE_KING: if (comics) return (1u << head) | (1u << 22); break;
    case ASH_PRESIDENTIAL: if (comics) return (1u << head) | (1u << 23); break;
    case ASH_ROYAL: if (groups == 32) return stock_body | (1u << head) | (0xfu << 28); break;
    case ASH_DOOM: if (groups == 28 || groups == 32) return (1u << head) | (1u << 26) | (1u << 27); break;
    default: break;
    }
    return stock_body | (1u << head);
}
void recomp_debug_set_extra_costumes(int count);
AshCostume recomp_debug_ash_costume(void);
int recomp_debug_medieval_ash(void);
#ifdef __cplusplus
}
#endif

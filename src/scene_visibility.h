#pragma once

#include <stdint.h>

typedef struct {
    uint32_t additional_sectors;
    float eye[3];
} SceneVisibility;

SceneVisibility recomp_scene_visibility(void);
uint32_t recomp_museum_visible_sectors(uint32_t native_sectors);
int recomp_nearby_scenery(const SceneVisibility *view, uint32_t record);
int recomp_nearby_actor(const SceneVisibility *view, uint32_t sector_visibility, uint32_t record);

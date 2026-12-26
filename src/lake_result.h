#pragma once
#include <stdint.h>

/* Snapshot on the apparent killing blow. The font is read synchronously
   while the arena is still loaded, before the movie graph starts. */
typedef struct {
    unsigned seconds;
    unsigned hits;
    const uint8_t *font;
} LakeResult;

#ifdef __cplusplus
extern "C" {
#endif
int recomp_play_lake_revival(const LakeResult *result);
#ifdef __cplusplus
}
#endif

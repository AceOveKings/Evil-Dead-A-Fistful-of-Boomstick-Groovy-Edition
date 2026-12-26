#pragma once
extern "C"
{
#include "kernel/nv2a_backend.h"
}

// Called on the render thread with the original sky program still active.
bool is_town_sedan_atlas(const Nv2aTexture &texture);
float town_studio_fill();
void paint_town_sedan_roof(uint32_t *const *mips, unsigned levels);
void draw_town_backdrop(const Nv2aSurface &surface, const Nv2aBatch &sky, unsigned frame,
                        void (*draw)(const Nv2aSurface *, const Nv2aBatch *));

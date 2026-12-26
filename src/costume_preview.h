#pragma once
#include <cstdint>
#include "debug_menu.h"

struct PreviewBackdrop {
    const uint32_t *pixels;
    int stride,width,height;
};

bool draw_costume_preview(uint32_t *panel, int stride, int x, int y, int width, int height, AshCostume costume,
                          double seconds, bool silhouette,const PreviewBackdrop &backdrop={});

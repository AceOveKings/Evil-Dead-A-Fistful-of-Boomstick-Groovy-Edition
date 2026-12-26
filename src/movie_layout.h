#pragma once
#include <windows.h>
#include "frontend_settings.h"

/* The Xbox encodes anamorphic frames. Calculate crops and padding in decoded
 * pixels, using the authored display aspect rather than the bitmap dimensions. */
typedef struct {
    RecompDisplaySize output;
    LONG width, height, canvas_w, canvas_h;
    LONG source_x, source_y, dest_x, dest_y;
} MovieLayout;

static inline MovieLayout movie_layout(LONG w, LONG h, int wide, int fill, RecompDisplaySize output)
{
    const int source_w = wide ? 16 : 4, source_h = wide ? 9 : 3;
    const int a = source_h * (int)output.width, b = source_w * (int)output.height;
    MovieLayout result = { output, w, h, w, h, 0, 0, 0, 0 };
    if (a > b) {
        if (fill) result.height = result.canvas_h = MulDiv(h,b,a);
        else result.canvas_w = MulDiv(w,a,b);
    } else if (a < b) {
        if (fill) result.width = result.canvas_w = MulDiv(w,a,b);
        else result.canvas_h = MulDiv(h,b,a);
    }
    result.source_x = (w-result.width)/2;
    result.source_y = (h-result.height)/2;
    result.dest_x = (result.canvas_w-result.width)/2;
    result.dest_y = (result.canvas_h-result.height)/2;
    return result;
}

static inline RecompDisplaySize movie_output(void)
{
    if (recomp_frontend_widescreen()) return recomp_display_size();
    RecompDisplaySize retail = {640,480};
    return retail;
}

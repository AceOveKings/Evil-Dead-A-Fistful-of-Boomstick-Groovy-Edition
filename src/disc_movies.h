#pragma once
#include <stdio.h>
#include <string.h>

/* Match the guest's requested movie, including its region and aspect.
 * Only the documentary is 4:3-only on the disc. Keep the native trigger
 * (and its ordering relative to the end-of-level save prompt) intact. */
typedef struct DiscMovie {
    const char *mode;
    const char *name;
    int widescreen;
    int frontend;
    int attract;
} DiscMovie;

enum { movieStart = 1, movieBack = 2, movieAccept = 4 };

/* Enter is Start during the trailer and A on the main menu. Treat both
 * as one held skip until release, even if the mapping changes mid-press. */
static inline unsigned movie_skip_held(unsigned previous, unsigned down)
{
    const unsigned confirm = movieStart | movieAccept;
    if (previous & confirm) previous |= confirm;
    return previous & down;
}

static inline int find_disc_movie(const char *path, DiscMovie *out)
{
    static const char *const modes[] = {"30FPS4x3", "30FPS16x9", "25FPS4x3", "25FPS16x9"};
    static const char *const films[] = {"intro", "mid", "outro", "making", "THQ", "VIS", "attract"};
    if (!path || !out) return 0;
    const size_t length = strlen(path);
    for (unsigned i = 0; i < sizeof modes / sizeof *modes; ++i) {
        for (unsigned j = 0; j < sizeof films / sizeof *films; ++j) {
            char relative[64];
            const size_t n = snprintf(relative, sizeof relative, "XMV\\%s\\%s.xmv", modes[i], films[j]);
            if (n > length || (n < length && path[length-n-1] != '\\') ||
                _stricmp(path + length - n, relative)) continue;
            out->name = films[j];
            out->mode = !strcmp(out->name, "making") ? modes[i & ~1u] : modes[i];
            out->widescreen = strstr(out->mode, "16x9") != NULL;
            out->attract = !strcmp(out->name, "attract");
            out->frontend = !strcmp(out->name, "THQ") || !strcmp(out->name, "VIS") || out->attract;
            return 1;
        }
    }
    return 0;
}

/* The gameplay trailer is about 8 dB louder than the opening THQ clip.
 * DirectShow uses hundredths of a dB, with -10000 for silence. */
static inline long disc_movie_volume(const DiscMovie *movie, long master)
{
    if (!movie || !movie->attract) return master;
    const long trimmed = master - 800;
    return trimmed < -10000 ? -10000 : trimmed;
}

/* The four retail gameplay reels run 72.24-72.41 s. Frame zero is black
 * until 1.601 s (NTSC) or 1.640 s (PAL). Leave at least one frame before
 * the original fade. Leave other runtimes alone. */
static inline int disc_movie_start_ms(const DiscMovie *movie, long long duration_ms)
{
    return movie && movie->attract && duration_ms >= 72000 && duration_ms < 73000 ? 1560 : 0;
}

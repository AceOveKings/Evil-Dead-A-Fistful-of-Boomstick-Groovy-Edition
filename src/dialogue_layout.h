#pragma once
#include <stddef.h>
#include <string.h>

enum { native_columns = 96 };

// The dialogue renderer treats @ and $ as authored line breaks. Keep each
// output line short enough for its native 100-byte scratch buffer as well.
static unsigned wrap_dialogue(const unsigned char *text, size_t length, char *out, float glyph_scale,
                              int (*advance)(unsigned char))
{
    const float available = .84f;
    size_t start = 0;
    unsigned lines = 0;
    while (start < length) {
        size_t end = start, last_break = start;
        float width = 0.f;
        while (end < length && text[end] != '@' && text[end] != '$') {
            // Retail scripts often spell an ellipsis as ". . .". Keep trailing
            // punctuation with its word, even when a space falls at the margin.
            if (text[end] == ' ' && end > start && text[end - 1] != ' ') {
                size_t word = end + 1;
                while (word < length && text[word] == ' ') ++word;
                if (word == length || !strchr(".,!?;:)]", text[word])) last_break = end;
            }
            float next = width + glyph_scale * advance(text[end]);
            if (end > start && (next > available || end - start >= native_columns - 1)) break;
            width = next;
            ++end;
            if (text[end - 1] == '-') last_break = end;
        }
        if (end < length && text[end] != '@' && text[end] != '$' && last_break > start)
            end = last_break;

        size_t visible = end;
        while (visible > start && text[visible - 1] == ' ') --visible;
        if (lines++) *out++ = '@';
        memcpy(out, text + start, visible - start);
        out += visible - start;
        start = end;
        while (start < length && text[start] == ' ') ++start;
        if (start < length && (text[start] == '@' || text[start] == '$')) ++start;
    }
    *out = 0;
    return lines;
}

// The in-engine conversation bar and subtitle coordinates use the same
// safe-area transform. Fit the whole cue including descenders, retaining
// the chosen scale for short cues. Rewrap each time the size changes.
static float fit_dialogue(const unsigned char *text, size_t length, char *out,
                          float requested, float units, float bar, float spacing,
                          int (*advance)(unsigned char))
{
    const float usable = bar * .90f;
    float size = requested, low = 0.f, high = requested;
    for (int i = 0; i < 9; ++i) {
        unsigned lines = wrap_dialogue(text, length, out, size * units, advance);
        if (size * (1.2f + (lines - 1) * spacing) <= usable) {
            if (!i) return size;
            low = size;
        } else {
            high = size;
        }
        size = .5f * (low + high);
    }
    wrap_dialogue(text, length, out, low * units, advance);
    return low;
}

#include "dialogue_layout.h"
#include <cmath>
#include <string>

static int advance(unsigned char c) { return c == ' ' ? 9 : 16; }

int main()
{
    const float bar = .18f, spacing = 1.5f, units = .675f / 26;
    for (int percent = 75; percent <= 200; percent += 25) {
        const float requested = .03f * percent / 100;
        for (const std::string &cue : {std::string("Hello."), std::string("One@Two$Three"),
                                       std::string("A@B@C@D@E@F@G"), std::string(350, 'x')}) {
            char out[768] = {};
            float size = fit_dialogue((const unsigned char *)cue.data(), cue.size(), out,
                                      requested, units, bar, spacing, advance);
            int lines = 1, cols = 0;
            std::string visible;
            for (const char *p = out; *p; ++p) {
                if (*p == '@') { ++lines; cols = 0; continue; }
                visible += *p;
                if (++cols >= native_columns || cols * size * units * 16 > .8401f) return 1;
            }
            std::string expected;
            for (char c : cue) if (c != '@' && c != '$') expected += c;
            if (visible != expected || size <= 0 || size > requested) return 2;
            if (size * (1.2f + (lines-1)*spacing) > bar*.90f) return 3;
            if ((cue == "Hello." || (cue == "One@Two$Three" && percent <= 125)) && size != requested) return 4;
        }
    }
}

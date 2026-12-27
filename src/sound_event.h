#pragma once
#include <cstdint>

namespace game_audio {
// The retail audio event hash advances six bits even for underscores.
constexpr uint32_t eventHash(const char *s) {
    uint32_t hash = 0;
    unsigned shift = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        unsigned value = c >= 'A' && c <= 'Z' ? c - 'A' + 11 :
                         c >= '0' && c <= '9' ? c - '0' + 1 : 0;
        hash ^= value << shift;
        shift += 6;
        if (shift > 25) shift -= 25;
    }
    return hash;
}
}

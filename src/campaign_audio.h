#pragma once

#include <stdint.h>
#ifdef __cplusplus
extern "C"
#endif
int game_music_stalled(uint32_t track, uint32_t cursor, int blocked);

#ifdef __cplusplus
#include "sound_event.h"
#include <algorithm>
#include <cstring>

namespace game_audio {
// One mono Xbox ADPCM block holds 64 samples. The VP reads it several
// times as it resamples. Only a change of address consumes another block.
// A recycled buffer can start at the tail, wrap or resubmit stale bytes.
// The game still controls pitch, pauses and the lifetime of the voice.
struct SpeechCursor {
    static constexpr size_t blockBytes = 36;
    uint32_t lastAddress = 0;
    size_t consumed = 0;
    bool corrected = false;

    void supply(uint32_t address, const uint8_t *source, size_t size, uint8_t *block) {
        if (!consumed || address != lastAddress) {
            lastAddress = address;
            consumed += blockBytes;
        }
        if (consumed > size) {
            std::memset(block, 0, blockBytes);
            return;
        }
        const auto *expected = source + consumed - blockBytes;
        if (std::memcmp(block, expected, blockBytes)) {
            std::memcpy(block, expected, blockBytes);
            corrected = true;
        }
    }
};

// Script and mixer run on different threads. A first sample only proves
// that playback began. Keep monitoring until the script leaves the cue.
struct SpeechProgress {
    unsigned blocks = 0;
    uint64_t lastChange = 0;

    bool needsRecovery(unsigned rendered, uint64_t elapsedMs, uint64_t durationMs) {
        if (rendered != blocks) {
            blocks = rendered;
            lastChange = elapsedMs;
            return false;
        }
        if (!blocks) return elapsedMs >= 280;
        return elapsedMs >= lastChange + 320 && elapsedMs + 150 < durationMs;
    }
};

// DirectSound can run dry during loading. A single dry frame, a pause or
// a track change isn't a stall. Require repeated observations from the
// running packet pump with no movement of the disc cursor.
struct MusicProgress {
    uint32_t track = 0, cursor = 0;
    uint64_t lastPoll = 0, since = 0, retryAt = 0;

    bool stalled(uint32_t current, uint32_t offset, bool blocked, uint64_t nowMs) {
        if (!blocked || current != track || offset != cursor || nowMs - lastPoll > 250) {
            since = nowMs;
            if (current != track) retryAt = 0;
        }
        track = current;
        cursor = offset;
        lastPoll = nowMs;
        if (!track || !blocked || nowMs < retryAt || nowMs - since < 1500) return false;
        retryAt = nowMs + 5000;
        return true;
    }
};

// The stock civilian HELP sound has a 30..200 unit falloff. Some streamed
// takes bypass it. Reject distant requests before they can displace speech.
struct CivilianCalls {
    // At most four speakers can be heard in a 20-second window. Keep
    // each one's cooldown even when two civilians take turns calling.
    struct Call { uint32_t actor; uint64_t when; };
    Call recent[4]{};
    unsigned next = 0;

    bool allow(uint32_t actor, float dx, float dy, float dz, bool scene, uint64_t nowMs) {
        if (scene || !actor || !(dx*dx + dy*dy + dz*dz < 200.f * 200.f)) return false;
        for (const auto &call : recent)
            if (call.actor && nowMs - call.when < (actor == call.actor ? 20000u : 5000u)) return false;
        recent[next] = {actor, nowMs};
        next = (next + 1) % 4;
        return true;
    }
};

// These are the level effects. Player lines, weapon lightning and the
// wardrobe have independent sounds.
constexpr bool isVortex(uint32_t event) {
    return event == eventHash("VORTEX_LOOP") || event == eventHash("VORTEX_MOANS") ||
           event == eventHash("VORTEX_RUMBLE") || event == eventHash("VORTEX_SPAWN") ||
           event == eventHash("VORTEX_LIGHTNIN");
}

// The VP renders 48 kHz stereo in small blocks. Start new bursts at the
// current target. Fade running loops down in 40 ms and back up in 350 ms.
inline void mixVortex(float (*samples)[2], unsigned count, float &gain, bool fresh, bool scene) {
    constexpr float quiet = .22f;
    const float target = scene ? quiet : 1.f;
    if (fresh) gain = target;
    if (gain == 1.f && !scene) return;
    for (unsigned i = 0; i < count; ++i) {
        gain = scene ? std::max(quiet, gain - (1.f - quiet) / 1920)
                     : std::min(1.f, gain + (1.f - quiet) / 16800);
        samples[i][0] *= gain;
        samples[i][1] *= gain;
    }
}
}
#endif

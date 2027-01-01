#pragma once
#include <cstdint>

// Count game updates separately from successful presents. The 30 fps limit
// drops presentations, while interpolation can add them above 60 fps.
struct GameplayTiming {
    struct Settings {
        unsigned width, height, cap;
        int vsync, lights;
        bool operator==(const Settings &s) const {
            return width==s.width && height==s.height && cap==s.cap && vsync==s.vsync && lights==s.lights;
        }
    };
    struct Sample {
        unsigned gameFps, presentFps, slow, longestMs, readbackMs;
    };
    bool update(bool playing, Settings current, uint64_t now, uint64_t readback,
                uint32_t presents, Sample &out) {
        if (!playing || now<=last || !last || !(settings==current)) {
            settings=current;
            reset(playing ? now : 0,presents);
            return false;
        }
        const auto dt=now-last;
        last=now;
        ++frames;
        if (dt>25000000ull) ++slow;
        if (dt>longest) longest=dt;
        if (readback>maxRead) maxRead=readback;
        const auto elapsed=now-start;
        if (elapsed<3000000000ull) return false;
        auto fps=[elapsed](uint32_t count) { return unsigned((count*1000000000ull+elapsed/2)/elapsed); };
        out={fps(frames),fps(presents-firstPresent),slow,unsigned((longest+500000)/1000000),
             unsigned((maxRead+500000)/1000000)};
        reset(now,presents);
        return true;
    }
private:
    Settings settings{};
    uint64_t last=0, start=0, longest=0, maxRead=0;
    uint32_t firstPresent=0, frames=0, slow=0;
    void reset(uint64_t now, uint32_t presents) {
        last=start=now;
        longest=maxRead=0;
        firstPresent=presents;
        frames=slow=0;
    }
};

#include "gameplay_timing.h"
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

int main() {
    GameplayTiming timer;
    GameplayTiming::Settings settings{1280,720,30,0,0};
    GameplayTiming::Sample out{};
    uint64_t now=1000000000ull;
    uint32_t presents=UINT32_MAX-7;
    auto tick=[&](bool playing,unsigned ms,unsigned shown,unsigned read=1) {
        now+=ms*1000000ull;
        presents+=shown;
        return timer.update(playing,settings,now,read*1000000ull,presents,out);
    };
    // A 30 fps limit, including a wrapping presenter counter.
    CHECK(!tick(true,0,0));
    for(int i=0;i<180;++i) CHECK(tick(true,i%3==0?16:17,i%2)==(i==179));
    CHECK(out.gameFps==60 && out.presentFps==30 && !out.slow && out.longestMs==17);
    CHECK(!tick(true,1900,0));
    CHECK(!tick(false,2000,0));
    CHECK(!tick(true,30000,1));
    CHECK(!tick(true,2500,0));
    settings.width=3840; settings.height=2160; settings.cap=120;
    CHECK(!tick(true,1500,0));
    // A burst of expensive readbacks at the new settings. The menu and
    // pre-change frames must not be counted in this sample.
    CHECK(!tick(true,50,2,29));
    for(int i=0;i<59;++i) CHECK(tick(true,50,2)==(i==58));
    CHECK(out.gameFps==20 && out.presentFps==40 && out.slow==60);
    CHECK(out.longestMs==50 && out.readbackMs==29);
    for(int i=0;i<150;++i) CHECK(tick(true,20,0)==(i==149));
    CHECK(out.gameFps==50 && out.presentFps==0 && !out.slow && out.readbackMs==1);
    return 0;
}

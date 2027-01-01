#include "campaign_audio.h"
#include <cmath>
#include <cstdio>
#include <limits>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

int main() {
    using namespace game_audio;
    CHECK(game_retry_saw_motor(1, -2.4f, 0, 0));
    CHECK(game_retry_saw_motor(1, 0.f, 0, 0));
    CHECK(!game_retry_saw_motor(1, 18.f, 0, 0));
    CHECK(!game_retry_saw_motor(0, -2.4f, 0, 0));
    CHECK(!game_retry_saw_motor(1, -2.4f, 1, 0));
    CHECK(!game_retry_saw_motor(1, -2.4f, 0, 1));
    CHECK(!game_retry_saw_motor(1, -1000.f, 0, 0));

    // A single center send is the entire Downtown conversation. A parity
    // fold would put all of it in the left speaker, even with a mono source.
    StereoMix mix;
    float bins[32][32]{}, output[32][2]{};
    for (auto &sample : bins[2]) sample = .122f;
    mix.render(bins, output, false);
    for (auto &frame : output) CHECK(frame[0] == .122f && frame[1] == frame[0]);
    for (int n = 0; n < 46; ++n) mix.render(bins, output, true);
    for (auto &frame : output) {
        CHECK(frame[0] == frame[1]);
        CHECK(std::abs(frame[0] - recoveryGain) < .00001f);
    }
    // Camera changes and overlapping shouts must not tilt the speech or
    // hard-mute left/right effects. Background returns gradually on skip.
    bins[0][0] = .5f;
    bins[7][0] = -.25f;
    mix.render(bins, output, true);
    CHECK(std::abs(output[0][0] - (recoveryGain + .3f)) < .00001f);
    CHECK(std::abs(output[0][1] - (recoveryGain - .15f)) < .00001f);
    std::memset(bins[2], 0, sizeof(bins[2]));
    mix.render(bins, output, false);
    CHECK(output[0][0] >= .3f && output[0][0] < .301f);
    for (int n = 0; n < 601; ++n) mix.render(bins, output, false);
    CHECK(output[0][0] == .5f && output[0][1] == -.25f);
    CHECK(output[1][0] == 0 && output[1][1] == 0);
    // Shared effect return, bass and front/rear pairs.
    bins[10][1] = .25f;
    bins[3][2] = .125f;
    bins[4][3] = .25f;
    bins[5][3] = -.5f;
    bins[0][4] = .2f;
    bins[1][4] = -.2f;
    mix.render(bins, output, false);
    CHECK(output[1][0] == .125f && output[1][1] == .125f);
    CHECK(output[2][0] == .0625f && output[2][1] == .0625f);
    CHECK(output[3][0] == .25f && output[3][1] == -.5f);
    CHECK(output[4][0] == .2f && output[4][1] == -.2f);
    std::memset(bins, 0, sizeof(bins));
    mix.render(bins, output, true);
    for (auto &frame : output) CHECK(frame[0] == 0 && frame[1] == 0);

    CivilianCalls calls;
    CHECK(!calls.allow(1, -678, -3, 421, false, 0));
    CHECK(!calls.allow(1, 160, 0, 120, false, 0));
    CHECK(!calls.allow(1, 0, std::numeric_limits<float>::quiet_NaN(), 0, false, 0));
    CHECK(!calls.allow(1, 3, 4, 5, true, 0));
    CHECK(calls.allow(1, 3, 4, 5, false, 0));
    CHECK(!calls.allow(2, 3, 4, 5, false, 120));
    CHECK(!calls.allow(1, 3, 4, 5, false, 5000));
    CHECK(calls.allow(1, 3, 4, 5, false, 20000));
    CHECK(calls.allow(2, 3, 4, 5, false, 25000));
    CHECK(!calls.allow(1, 3, 4, 5, false, 30000));
    CHECK(calls.allow(3, 3, 4, 5, false, 30000));
    CHECK(calls.allow(4, 3, 4, 5, false, 35000));
    CHECK(calls.allow(1, 3, 4, 5, false, 40000));
    CHECK(!calls.allow(2, 3, 4, 5, false, 40001));
    CHECK(calls.allow(2, 3, 4, 5, false, 45000));

    CHECK(sceneEffect(eventHash("VORTEX_LOOP")) == vortexEffect);
    CHECK(sceneEffect(eventHash("VORTEX_LIGHTNIN")) == vortexEffect);
    CHECK(sceneEffect(eventHash("THUNDER")) == thunderEffect);
    CHECK(!sceneEffect(eventHash("GAME_LIGHTNING")));
    CHECK(!sceneEffect(eventHash("RAIN")));
    CHECK(!sceneEffect(eventHash("SHOTGUN_FIRE")));
    CHECK(!sceneEffect(eventHash("ASH_VORTEX_CAUGHT")));
    float gain = 1.f, samples[32][2]{};
    for (unsigned effect : {vortexEffect, thunderEffect}) {
        const float quiet = effect == thunderEffect ? .16f : .22f;
        samples[0][0] = .5f;
        samples[0][1] = -.5f;
        mixAmbience(effect, samples, 32, gain, true, true);
        CHECK(samples[0][0] == .5f * quiet && samples[0][1] == -.5f * quiet);
        mixAmbience(effect, samples, 32, gain, false, false);
        CHECK(gain > quiet && gain < quiet + .01f);
        for (int i = 0; i < 530; ++i) mixAmbience(effect, samples, 32, gain, false, false);
        CHECK(gain == 1.f);
        mixAmbience(effect, samples, 32, gain, false, true);
        CHECK(gain < 1.f && gain > quiet);
        for (int i = 0; i < 60; ++i) mixAmbience(effect, samples, 32, gain, false, true);
        CHECK(gain == quiet);
        // A reused slot outside a scene must be at full volume immediately.
        samples[0][0] = .5f;
        mixAmbience(effect, samples, 32, gain, true, false);
        CHECK(gain == 1.f && samples[0][0] == .5f);
    }

    // Simulate a stream submitted tail-first. Re-reading one address for
    // resampling must not consume another block, even after a buffer wrap.
    constexpr size_t bytes = SpeechCursor::blockBytes;
    uint8_t take[4 * bytes], block[bytes];
    for (size_t i = 0; i < sizeof(take); ++i) take[i] = uint8_t(i + 1);
    SpeechCursor clean, rotated;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t address = (i % 2) * bytes;
        const auto *expected = take + i * bytes;
        for (int read = 0; read < 3; ++read) {
            std::memcpy(block, expected, bytes);
            clean.supply(address, take, sizeof(take), block);
            CHECK(!clean.corrected && !std::memcmp(block, expected, bytes));
            std::memcpy(block, take + (i + 3) % 4 * bytes, bytes);
            rotated.supply(address, take, sizeof(take), block);
            CHECK(rotated.corrected && !std::memcmp(block, expected, bytes));
        }
    }
    // A late duplicate packet cannot restart the same line. A new voice
    // reusing that hardware slot must still start at its own first block.
    rotated.supply(0, take, sizeof(take), block);
    for (auto byte : block) CHECK(!byte);
    SpeechCursor next;
    next.supply(0, take, sizeof(take), block);
    CHECK(!std::memcmp(block, take, bytes));

    SpeechProgress line;
    CHECK(!line.needsRecovery(0, 270, 2000));
    CHECK(line.needsRecovery(0, 280, 2000));
    CHECK(!line.needsRecovery(15, 280, 2000));
    CHECK(!line.needsRecovery(400, 600, 2000));
    CHECK(!line.needsRecovery(400, 910, 2000));
    CHECK(line.needsRecovery(400, 920, 2000));
    CHECK(!line.needsRecovery(400, 1900, 2000));

    MusicProgress music;
    for (unsigned ms = 0; ms < 5000; ms += 50)
        CHECK(!music.stalled(1, ms / 500, true, ms));
    CHECK(!music.stalled(1, 9, true, 8000)); // pause
    CHECK(!music.stalled(1, 9, false, 8200));
    for (unsigned ms = 8300; ms < 9700; ms += 100)
        CHECK(!music.stalled(1, 9, true, ms));
    CHECK(music.stalled(1, 9, true, 9700));
    CHECK(!music.stalled(1, 9, true, 9800));
    CHECK(!music.stalled(2, 9, true, 9900));
    return 0;
}

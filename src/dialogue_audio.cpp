#include "dialogue_audio.h"
#include "campaign_audio.h"
#include "apu/apu.h"
#include "ash_voice.h"
#include "ashley_voice.h"
#include "debug_menu.h"
#include "platform/host_time.h"
extern "C" {
#include "apu/apu_xaudio2.h"
#include "kernel/kernel.h"
}
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>
extern "C" ptrdiff_t xbox_GetMemoryOffset(void);

using Bytes = std::vector<uint8_t>;
struct DialoguePlayback {
    std::shared_ptr<const Bytes> encoded;
    game_audio::SpeechCursor cursor; // mixer thread only
    std::atomic<unsigned> heardSamples{};
    std::atomic<bool> replaced{};
};

namespace {
template <class T> T ram(uint32_t a) {
    T v;
    std::memcpy(&v, (const void *)(xbox_GetMemoryOffset() + uintptr_t(a)), sizeof(v));
    return v;
}
struct Take {
    uint32_t offset, size, rate;
    bool ash;
};
struct SpeechBank {
    Bytes header;
    std::unordered_map<uint32_t, std::shared_ptr<const Bytes>> audio;
};
// Only hand over a shared pointer when DirectSound rebinds a slot. Ordinary
// block reads never lock, allocate, seek, or touch the game's bank memory.
struct VoiceSlot {
    SpokenLine pending;
    std::atomic<unsigned> revision{};
    unsigned seen = 0;
    SpokenLine active;
};
std::array<VoiceSlot, 256> streams;
std::atomic<unsigned> corrections{};
SpokenLine currentLine;
Take currentTake{};
std::unordered_map<uint32_t, Take> takes;
std::array<std::atomic<uint32_t>, 256> slotKey{};
std::atomic<uint32_t> wanted{}, owner{};
std::atomic<unsigned> renderedBlocks{};
game_audio::SpeechProgress progress;
std::atomic<bool> inScene{};
uint32_t serial = 1;
unsigned bank;
uint64_t start, pauseAt;
int channel = -1;
bool played, resumeRecovery, trace;
std::vector<int16_t> pcm;
std::string bankPath(unsigned n, const std::string &name = "vo") {
    return "game/Audio/Level" + std::to_string(n) + "/" + name;
}
Bytes read(const std::string &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f)
        return {};
    auto n = f.tellg();
    if (n <= 0 || n > 8 * 1024 * 1024)
        return {};
    Bytes b(static_cast<size_t>(n));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char *>(b.data()), n))
        return {};
    return b;
}
uint32_t le(const Bytes &d, size_t p) {
    uint32_t v = 0;
    if (p + 4 <= d.size())
        std::memcpy(&v, d.data() + p, 4);
    return v;
}
Take sampleAt(const Bytes &header, uint32_t index) {
    if (index >= le(header, 0)) return {};
    const size_t p = 16 + size_t(index) * 92;
    if (p + 92 > header.size() || le(header, p+4) != 1 || le(header, p+20) != 0x10069)
        return {};
    const Take take{le(header,p+40), le(header,p+44), le(header,p+24), false};
    if (!take.size || take.size % 36 || take.size > 4*1024*1024 || take.rate < 8000 || take.rate > 96000)
        return {};
    return take;
}
Bytes readTake(const std::string &prefix, const Take &t) {
    std::ifstream f(prefix + "_XB.sbk", std::ios::binary);
    Bytes raw(t.size);
    if (!f.seekg(t.offset) || !f.read(reinterpret_cast<char *>(raw.data()), t.size)) return {};
    return raw;
}
void setBank(unsigned b) {
    bank = b;
    takes.clear();
    const auto prefix = bankPath(b);
    const auto e = read(prefix + ".ebf"), h = read(prefix + "_XB.sbh");
    const uint32_t n = le(e, 28);
    size_t variants = 44 + size_t(n) * 156;
    if (n > 4096 || variants > e.size())
        return;
    for (unsigned i = 0; i < n; ++i) {
        size_t row = 44 + i * 156;
        unsigned cnt = e[row + 151];
        if (variants + size_t(cnt) * 36 > e.size())
            break;
        // For multi-take events, wait for the game's random choice. Never
        // start recovery with an arbitrary recording of a different length.
        if (cnt) takes.emplace(le(e, row+132), cnt == 1 ? sampleAt(h, le(e, variants+4)) : Take{});
        variants += 36 * cnt;
    }
}
void mixStereo(const float bins[32][32], float out[32][2]) {
    static game_audio::StereoMix mix;
    mix.render(bins, out, inScene.load(std::memory_order_relaxed) &&
                          wanted.load(std::memory_order_acquire) != 0);
}
void meter(unsigned slot, const float (*samples)[2], unsigned n, float gain) {
    if (slot >= 256 || gain <= .00001f)
        return;
    auto k = wanted.load(std::memory_order_acquire);
    if (!k || slotKey[slot].load(std::memory_order_relaxed) != k)
        return;
    const float threshold = renderedBlocks.load(std::memory_order_relaxed) ? .000001f : .00048f;
    for (unsigned i = 0; i < n; ++i)
        if (gain * std::max(std::fabs(samples[i][0]), std::fabs(samples[i][1])) > threshold) {
            const auto &line = streams[slot].active;
            if (line)
                line->heardSamples.store(unsigned(line->cursor.consumed / 36 * 64), std::memory_order_relaxed);
            renderedBlocks.fetch_add(1, std::memory_order_release);
            break;
        }
}
bool decode(Take t) {
    // Costume replacement edits a private copy of the same selected take.
    Bytes raw = currentLine ? *currentLine->encoded : readTake(bankPath(bank), t);
    if (raw.size() != t.size) return false;
    static constexpr int step[] = {
        7,    8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,   28,
        31,   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,  118,
        130,  143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,  494,
        544,  598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878, 2066,
        2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845, 8630,
        9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    static constexpr int change[] = {-1, -1, -1, -1, 2, 4, 6, 8};
    auto costume = recomp_debug_ash_costume();
    const bool ashley = t.ash && recomp_use_ashley_voice(costume);
    if (ashley)
        recomp_prepare_ashley_voice();
    ++serial;
    pcm.resize(t.size / 36 * 64);
    size_t o = 0;
    for (unsigned off = 0; off < t.size; off += 36) {
        auto *p = raw.data() + off;
        if (ashley)
            replaceAshleyBlock(256, serial, off, p);
        int v = int16_t(p[0] | (p[1] << 8)), idx = std::min(88, int(p[2]));
        pcm[o++] = int16_t(v);
        for (int j = 0; j < 63; ++j) {
            int c = (p[4 + j / 2] >> ((j & 1) * 4)) & 15, s = step[idx];
            int delta = (s >> 3) + ((c & 1) ? (s >> 2) : 0) + ((c & 2) ? (s >> 1) : 0) + ((c & 4) ? s : 0);
            v = std::max(-32768, std::min(32767, v + ((c & 8) ? -delta : delta)));
            idx = std::max(0, std::min(88, idx + change[c & 7]));
            pcm[o++] = int16_t(v);
        }
    }
    // Keep the clock and intelligibility of the original take for the Deadite double.
    if (t.ash && costume == ASH_DEADITE) {
        for (size_t i = pcm.size(); i-- > 0;) {
            const int dry = pcm[i], echo = i >= 430 ? pcm[i - 430] : 0;
            pcm[i] = int16_t(std::max(-32768, std::min(32767, (dry * 4 + echo) / 5)));
        }
    }
    return true;
}
void clearLine() {
    wanted.store(0, std::memory_order_release);
    currentLine.reset();
    currentTake = {};
    if (channel >= 0 && played)
        apu_mixer_stop(channel);
    owner.store(0, std::memory_order_release);
    renderedBlocks.store(0, std::memory_order_relaxed);
    progress = {};
    start = 0;
    played = false;
    resumeRecovery = false;
    pauseAt = 0;
}
// Keep enough context in the existing local bug log to distinguish a
// backed-up device, a stuck stream cursor and an exhausted voice pool.
void reportPlayback(uint64_t now) {
    static uint64_t next;
    if (now < next) return;
    next = now + 15000000000ull;
    xbox_log(XBOX_LOG_INFO, "AUDIO",
             "STORY map=%u scene=%u events=%u voices=%u music=%u paused=%u cursor=%u audio_ms=%d underruns=%u voice_fixes=%u",
             ram<uint32_t>(0x163c6dc)+1, ram<uint32_t>(0x1609e20),
             ram<uint32_t>(0x13ceb14), ram<uint32_t>(0x15eeb78),
             ram<uint32_t>(0x13e85c8), ram<uint32_t>(0x13e85cc), ram<uint32_t>(0x13e85b8),
             std::max(0,xa2_queued_samples())/48, xa2_underruns(), corrections.load(std::memory_order_relaxed));
}
} // namespace
void dialogue_audio_init() {
    trace = std::getenv("RECOMP_TRACE_ASH_VOICE") != nullptr;
    apu_set_voice_meter(meter);
    apu_set_stereo_mix(mixStereo);
}
extern "C" void dialogue_audio_end_cue() { clearLine(); }
extern "C" void dialogue_audio_begin_cue(uint32_t ptr) {
    if (start) clearLine();
    // Follow the script's sound request. Subtitle text can be disabled, repeated
    // by two speakers, or left on screen after a cut to a silent camera.
    if (ptr < 0x10000 || ptr > 0x83ffefff || (ptr >= 0x08000000 && ptr < 0x80000000))
        return;
    const char *p = (const char *)(xbox_GetMemoryOffset() + uintptr_t(ptr));
    const auto n = strnlen(p, 21);
    if (!n || n > 20)
        return;
    std::string name(p, n);
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; });
    const auto map = ram<uint32_t>(0x163c6dc);
    if (map >= 13)
        return;
    if (map + 1 != bank)
        setBank(map + 1);
    const auto k = game_audio::eventHash(name.c_str());
    auto it = takes.find(k);
    if (it == takes.end())
        return;
    currentTake = it->second;
    currentTake.ash = name.find("_ASH_") != std::string::npos;
    start = xbox_HostNowNs();
    wanted.store(k, std::memory_order_release);
    if (trace)
        std::fprintf(stderr, "[Dialogue] monitoring bank %u cue %08x %s\n", bank, k, name.c_str());
}
SpokenLine dialogue_audio_select(uint32_t bankRecord, uint32_t event, uint32_t index) {
    const auto map = ram<uint32_t>(0x163c6dc);
    if (map >= 13) return {};
    // Bank labels in the Xbox event table are short names such as "vo.".
    const auto *name = reinterpret_cast<const char *>(xbox_GetMemoryOffset() + uintptr_t(bankRecord));
    size_t n = 0;
    while (n < 6 && std::isalnum(static_cast<unsigned char>(name[n]))) ++n;
    if (!n || n > 5 || name[n] != '.') return {};
    const bool scripted = !_strnicmp(name,"vo.",3) && event == wanted.load(std::memory_order_acquire);
    if (scripted && currentLine) return currentLine;

    // The game thread chooses a take once. Cache only the streamed mono
    // speech used in this level. Voices still playing retain their own copy.
    static uint32_t level = UINT32_MAX;
    static std::unordered_map<std::string, SpeechBank> cache;
    if (level != map) { cache.clear(); level = map; }
    const std::string label(name, n);
    auto entry = cache.find(label);
    if (entry == cache.end()) {
        entry = cache.emplace(label, SpeechBank{}).first;
        entry->second.header = read(bankPath(map + 1, label) + "_XB.sbh");
    }
    auto &sounds = entry->second;
    auto take = sampleAt(sounds.header, index);
    if (!take.size) return {};
    // A level change or a custom map can reuse a bank name and row number.
    // Never replace a voice unless the loaded sample matches the disk bank.
    const auto valid = [](uint32_t p) {
        return (p >= 0x10000u && p < 0x07ffffc0u) || (p >= 0x80000000u && p < 0x83ffffc0u);
    };
    const auto handle = ram<uint32_t>(bankRecord + 0x18);
    if (!valid(handle)) return {};
    const auto rows = ram<uint32_t>(handle + 0x34);
    const auto row = rows + index * 92;
    if (!valid(rows) || !valid(row) || ram<uint32_t>(row + 4) != 1 ||
        ram<uint32_t>(row + 20) != 0x10069 || ram<uint32_t>(row + 24) != take.rate ||
        ram<uint32_t>(row + 40) != take.offset || ram<uint32_t>(row + 44) != take.size)
        return {};
    auto &audio = sounds.audio[index];
    if (!audio) {
        auto raw = readTake(bankPath(map+1, label), take);
        if (raw.empty()) return {};
        audio = std::make_shared<const Bytes>(std::move(raw));
    }
    auto line = std::make_shared<DialoguePlayback>();
    line->encoded = audio;
    if (scripted) {
        take.ash = currentTake.ash;
        currentTake = take;
        line->replaced.store(played, std::memory_order_relaxed);
        currentLine = line;
    }
    return line;
}
void dialogue_audio_route(unsigned slot, uint32_t event, const SpokenLine &line) {
    if (slot >= streams.size()) return;
    auto &s = streams[slot];
    std::atomic_store(&s.pending, line);
    s.revision.fetch_add(1, std::memory_order_release);
    slotKey[slot].store(event, std::memory_order_relaxed);
}
void dialogue_audio_block(unsigned slot, uint32_t address, uint8_t *block) {
    auto &s = streams[slot];
    const auto revision = s.revision.load(std::memory_order_acquire);
    if (s.seen != revision) {
        s.active = std::atomic_load(&s.pending);
        s.seen = revision;
    }
    if (!s.active) return;
    auto &cursor = s.active->cursor;
    const auto &data = *s.active->encoded;
    const bool fixed = cursor.corrected;
    cursor.supply(address, data.data(), data.size(), block);
    if (!fixed && cursor.corrected) corrections.fetch_add(1, std::memory_order_relaxed);
}
bool dialogue_audio_owns(unsigned slot) {
    uint32_t k = owner.load(std::memory_order_relaxed);
    if (slot >= streams.size()) return false;
    if (k && slotKey[slot].load(std::memory_order_relaxed) == k) return true;
    // Keep a late native packet silent even after the script moves on to
    // the next cue. A new binding of this slot gets a fresh playback.
    const auto &s = streams[slot];
    return s.active && s.seen == s.revision.load(std::memory_order_acquire) &&
           s.active->replaced.load(std::memory_order_acquire);
}
bool dialogue_audio_scene() { return inScene.load(std::memory_order_relaxed); }
void dialogue_audio_tick(bool active, bool paused, bool campaign) {
    // Use the combat queue during campaign play too. Let menus and loading
    // screens retain the larger reserve around file and device changes.
    static bool shortQueue = false;
    const bool playing = campaign && !paused;
    if (shortQueue != playing) {
        apu_set_low_latency(playing);
        shortQueue = playing;
    }
    // Hold the mix through the gaps between speakers and across a pause.
    inScene.store(active, std::memory_order_relaxed);
    if (!start && !playing)
        return;
    const uint64_t now = xbox_HostNowNs();
    if (playing) reportPlayback(now);
    if (!start) return;
    if (!active) {
        clearLine();
        return;
    }
    const auto state = ram<uint32_t>(0x1609e20);
    if (paused) {
        if (!pauseAt) {
            pauseAt = now;
            if (played && channel >= 0) {
                int running = 0;
                apu_mixer_get_state(channel, nullptr, &running, nullptr);
                resumeRecovery = running != 0;
                if (resumeRecovery) apu_mixer_stop(channel);
            }
        }
        return;
    }
    if (pauseAt) {
        start += now - pauseAt;
        pauseAt = 0;
        if (resumeRecovery) {
            apu_mixer_play(channel, 0);
            resumeRecovery = false;
        }
    }
    uint32_t k = wanted.load(std::memory_order_relaxed);
    if (!k || state == 4 || played || now < start)
        return;
    const Take &t = currentTake;
    const unsigned blocks = renderedBlocks.load(std::memory_order_acquire);
    const auto ms = (now - start) / 1000000ull;
    if (!t.rate || !progress.needsRecovery(blocks, ms, (t.size / 36) * 64000ull / t.rate))
        return;
    const float fx = std::min(1.f, ram<uint8_t>(0x163c6f8) / 254.f);
    if (fx <= 0)
        return;
    if (!decode(t)) {
        wanted.store(0, std::memory_order_release);
        return;
    }
    if (renderedBlocks.load(std::memory_order_acquire) != blocks)
        return;
    // The silence while detecting a stall isn't speech. Continue from the
    // last audible block instead of skipping ahead by that entire interval.
    const size_t heard = currentLine ? currentLine->heardSamples.load(std::memory_order_acquire) : 0;
    const size_t offset = heard ? heard : (blocks ? progress.lastChange * t.rate / 1000 : 0);
    if (offset >= pcm.size()) return;
    if (offset) {
        const size_t fade = std::min<size_t>(pcm.size() - offset, t.rate / 200);
        for (size_t i = 0; i < fade; ++i)
            pcm[offset+i] = int16_t(int(pcm[offset+i]) * int(i) / int(fade));
    }
    if (channel < 0)
        channel = apu_mixer_alloc_voice();
    if (channel < 0)
        return;
    auto *v = apu_mixer_get_voice(channel);
    if (!v)
        return;
    owner.store(k, std::memory_order_release);
    if (currentLine) currentLine->replaced.store(true, std::memory_order_release);
    played = true;
    v->pcm_data = pcm.data();
    v->pcm_bytes = uint32_t(pcm.size() * 2);
    v->sample_rate = t.rate;
    v->num_channels = 1;
    v->volume = game_audio::recoveryGain * fx;
    apu_mixer_set_position(channel, uint32_t(offset * sizeof(int16_t)));
    apu_mixer_play(channel, 0);
    xbox_log(XBOX_LOG_INFO, "AUDIO", "Dialogue recovered map=%u offset_ms=%u", bank,
             unsigned(offset * 1000 / t.rate));
    if (trace)
        std::fprintf(stderr, "[Dialogue] recovered bank %u cue %08x at sample %zu\n", bank, k, offset);
}

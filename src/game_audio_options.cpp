#include "game_audio_options.h"
#include "campaign_audio.h"
#include "cast_effects.h"
#include <windows.h>
#include <dshow.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <atomic>
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <cstring>
#include <fstream>
#include <cstdio>
#include "apu/apu.h"
extern "C" {
#include "apu/apu_xaudio2.h"
#include "kernel/kernel.h"
}

extern "C" int game_music_stalled(uint32_t track, uint32_t cursor, int blocked) {
    static thread_local game_audio::MusicProgress progress;
    const bool stalled = progress.stalled(track, cursor, blocked != 0, GetTickCount64());
    if (stalled) xbox_log(XBOX_LOG_INFO, "AUDIO", "Music queue recovery cursor=%u", cursor);
    return stalled;
}

namespace {
using Microsoft::WRL::ComPtr;
struct ComScope {
    HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComScope() { if (SUCCEEDED(status)) CoUninitialize(); }
};
std::atomic<long> movieVolume{0};
std::mutex gainLock;
float masterGain = 1.f;
unsigned sceneGain=256;
bool backgroundMute = false;

void applyGain() {
    float gain = backgroundMute ? 0.f : masterGain;
    xa2_set_gain(gain * (float(sceneGain)/256.f));
    movieVolume.store(gain > 0.f ? std::lround(2000.f * std::log10(gain)) : -10000L);
}
int achievementVoice = -1;
int wardrobeVoice = -1;
int vortexVoice = -1;
std::mutex endpointLock;
std::wstring movieDeviceGuid;

std::wstring property(IPropertyStore *store, const PROPERTYKEY &key) {
    PROPVARIANT value{};
    std::wstring result;
    if (SUCCEEDED(store->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        result = value.pwszVal;
    PropVariantClear(&value);
    return result;
}
}

std::vector<int16_t> game_audio_load_effect(const char *path) {
    std::ifstream file(path, std::ios::binary);
    char header[12];
    if (!file.read(header, 12) || std::memcmp(header, "RIFF", 4) ||
            std::memcmp(header + 8, "WAVE", 4))
        return {};
    bool formatOK = false;
    char tag[4];
    uint32_t size;
    while (file.read(tag, 4) && file.read(reinterpret_cast<char *>(&size), 4) &&
                  size <= 4 * 1024 * 1024) {
        if (!std::memcmp(tag, "fmt ", 4) && size >= 16) {
            uint16_t fmt[8];
            if (!file.read(reinterpret_cast<char *>(fmt), 16))
                return {};
            formatOK = fmt[0] == 1 && fmt[1] == 1 && fmt[2] == 24000 && fmt[3] == 0 &&
                                  fmt[7] == 16;
            file.seekg((size + 1u) / 2 * 2u - 16, std::ios::cur);
        } else if (!std::memcmp(tag, "data", 4) && formatOK && size > 0 &&
                              !(size & 1)) {
            std::vector<int16_t> pcm(size / 2);
            if (file.read(reinterpret_cast<char *>(pcm.data()), size))
                return pcm;
            return {};
        } else
            file.seekg((size + 1u) / 2 * 2u, std::ios::cur);
    }
    return {};
}

void game_audio_init_achievement() {
    // Reserve this one-shot on the startup thread, before the title can
    // allocate DirectSound voices. The PCM stays valid across scene loads.
    static const auto cue = game_audio_load_effect("media/achievement-groovy.wav");
    if (achievementVoice >= 0 || cue.empty()) return;
    achievementVoice = apu_mixer_alloc_voice();
    if (achievementVoice < 0) return;
    auto *voice = apu_mixer_get_voice(achievementVoice);
    voice->pcm_data = cue.data();
    voice->pcm_bytes = static_cast<uint32_t>(cue.size() * sizeof(int16_t));
    voice->num_channels = 1;
    voice->sample_rate = 24000;
}

void game_audio_play_achievement(float effectsVolume) {
    if (achievementVoice < 0 || effectsVolume <= 0.f) return;
    apu_mixer_stop(achievementVoice);
    apu_mixer_get_voice(achievementVoice)->volume = .08f * effectsVolume;
    apu_mixer_set_position(achievementVoice,0);
    apu_mixer_play(achievementVoice,0);
}

void game_audio_init_wardrobe() {
    if (wardrobeVoice >= 0) return;
    static const int16_t silence = 0;
    // A stopped slot stays reserved only while it has a PCM buffer.
    for (int *channel : {&wardrobeVoice, &vortexVoice}) {
        *channel = apu_mixer_alloc_voice();
        if (*channel < 0) return;
        auto *v = apu_mixer_get_voice(*channel);
        v->pcm_data = &silence;
        v->pcm_bytes = sizeof(silence);
        v->sample_rate = 24000;
        v->num_channels = 1;
    }
}

namespace {
void playWardrobeCue(int channel, const std::vector<int16_t> &cue, float gain, unsigned rate = 24000, unsigned channels = 1) {
    if (channel < 0 || cue.empty()) return;
    apu_mixer_stop(channel);
    if (gain <= 0.f) return;
    auto *voice = apu_mixer_get_voice(channel);
    voice->pcm_data = cue.data();
    voice->pcm_bytes = static_cast<uint32_t>(cue.size()*sizeof(int16_t));
    voice->num_channels = channels;
    voice->sample_rate = rate;
    voice->volume = gain;
    apu_mixer_set_position(channel,0);
    apu_mixer_play(channel,0);
}

// The two tracks share a timeline, including the pauses between cues.
// Start both on the first shot so a slow frame can't trigger a late line.
struct RevealTrack {
    std::vector<int16_t> pcm;
    std::vector<int16_t> tail;

    void stop(int channel) {
        auto *voice = apu_mixer_get_voice(channel);
        if (!voice || pcm.empty() || voice->pcm_data != pcm.data()) return;
        apu_mixer_stop(channel);
        uint32_t bytes = 0;
        apu_mixer_get_state(channel, &bytes, nullptr, nullptr);
        const size_t first = bytes / sizeof(int16_t);
        if (!first || first >= pcm.size()) return; // Naturally finished or never started.

        // Ease out 32 ms from the exact sample where the skip interrupted us.
        // Keep the fade alive for the mixer, without touching the room music.
        tail.resize(std::min<size_t>(768, pcm.size() - first));
        for (size_t i = 0; i < tail.size(); ++i)
            tail[i] = int16_t(pcm[first+i] * (1.f - float(i+1)/float(tail.size())));
        playWardrobeCue(channel, tail, voice->volume);
    }
};
// A short latch double-click, then the irregular stick/slip of the hinges.
// Generate once at the mixer's cue rate so the tour needs no extra files.
static std::vector<int16_t> doorSound() {
    constexpr int rate=24000;
    constexpr float tau=6.2831853f;
    std::vector<int16_t> samples(rate*23/10);
    unsigned seed=1703;
    float wood=0.f, phase=0.f;
    for (int i=0;i<int(samples.size());++i) {
        const float t=float(i)/rate;
        seed=1664525u*seed+1013904223u;
        const float noise=float(seed>>8)/8388608.f-1.f;
        wood+=.14f*(noise-wood);
        float sample=0.f;
        for (float start : {0.f,.098f}) {
            const float s=t-start;
            if (s<0.f || s>.38f) continue;
            const float hz=start==0.f ? 214.f : 91.f;
            sample+=std::exp(-24.f*s)*(.35f*std::sin(tau*hz*s)+.8f*wood)
                  + std::exp(-110.f*s)*(.45f*noise+.25f*std::sin(tau*1475.f*s));
        }
        const float sweep=std::max(0.f,std::min(1.f,(t-.13f)/1.78f));
        const float pressure=std::sin(sweep*3.1415927f);
        phase+=(48.f+56.f*pressure+14.f*std::sin(13.f*t)+85.f*wood)/rate;
        phase-=std::floor(phase);
        const float scrape=std::exp(-6.f*phase)*std::sin(tau*4.f*phase);
        sample+=pressure*(.5f+.26f*std::sin(24.f*t)+.2f*std::sin(37.f*t))*(wood+.48f*scrape);
        // Two early reflections in the stone hall.
        if (i>=1152) sample+=.21f*samples[i-1152]/14000.f;
        if (i>=1968) sample+=.13f*samples[i-1968]/14000.f;
        samples[i]=int16_t(14000.f*std::max(-2.f,std::min(2.f,sample)));
    }
    return samples;
}
struct CrownAudio {
    RevealTrack effects{game_audio_load_effect("media/museum/crown-ash.wav"), {}};
    RevealTrack music{game_audio_load_effect("media/museum/crown-score.wav"), {}};
};
CrownAudio &crownAudio() {
    static CrownAudio audio;
    return audio;
}
}

// Recreate the two-attempt miscast from the player's own U.S. sound bank.
// The second SPELL_FAIL starts under the fading end of the first attempt.
static std::vector<int16_t> castDialogue() {
    std::ifstream header("game/Audio/Level5/La_XB.sbh",std::ios::binary);
    std::ifstream bank("game/Audio/Level5/La_XB.sbk",std::ios::binary);
    constexpr unsigned block=72, frames=64, bytes=170640, count=bytes/block*frames;
    constexpr unsigned fade=55456, restart=62336, end=71264; // 1.733, 1.948, 2.227 s
    static_assert((count+restart)*1000u==32000u*miscast::durationMs);
    std::vector<uint8_t> data(bytes);
    std::vector<int16_t> pcm(count*2);
    std::vector<double> mix((count+restart)*2);
    for (unsigned i=0;i<2;++i) {
        uint32_t row[23];
        if (!header.seekg(16+(188+i)*sizeof row).read(reinterpret_cast<char*>(row),sizeof row) ||
            row[5]!=0x20069 || row[6]!=32000 || row[8]!=0x40048 || row[11]!=bytes ||
            !bank.seekg(row[10]).read(reinterpret_cast<char*>(data.data()),bytes)) return {};
        for (unsigned j=0;j<bytes/block;++j)
            apu_decode_stereo_block(pcm.data()+j*frames*2,data.data()+j*block);
        for (unsigned j=0;j<(i ? count : end);++j) {
            double gain=1;
            if (!i && j>=fade)
                gain=std::pow(.5+.5*std::cos(3.141592653589793*(j-fade)/(end-fade-1)),1.38);
            for (unsigned ch=0;ch<2;++ch)
                mix[2*(i*restart+j)+ch]+=pcm[2*j+ch]*gain;
        }
    }
    double peak=1;
    for (double x:mix) peak=std::max(peak,std::abs(x));
    pcm.resize(mix.size());
    for (size_t i=0;i<mix.size();++i) pcm[i]=int16_t(std::lround(mix[i]*30000/peak));
    return pcm;
}

// SPELL_LIGHTNING uses the mono variant of the same Xbox ADPCM format.
// Route a separate, quiet effects track through the spare portal channel.
static std::vector<int16_t> castLightning() {
    constexpr unsigned rate=44100, bytes=103968;
    std::ifstream header("game/Audio/Level5/La_XB.sbh",std::ios::binary);
    std::ifstream bank("game/Audio/Level5/La_XB.sbk",std::ios::binary);
    uint32_t row[23];
    std::vector<uint8_t> data(bytes);
    if (!header.seekg(16+200*sizeof row).read(reinterpret_cast<char*>(row),sizeof row) ||
        row[5]!=0x10069 || row[6]!=rate || row[8]!=0x40024 || row[11]!=bytes ||
        !bank.seekg(row[10]).read(reinterpret_cast<char*>(data.data()),bytes)) return {};
    std::vector<int16_t> zap(bytes/36*64);
    for (unsigned i=0;i<bytes/36;++i) {
        // Interleave the predictor and eight data words with a silent right channel.
        uint8_t block[72]{};
        for (unsigned j=0;j<9;++j) std::memcpy(block+8*j,data.data()+36*i+4*j,4);
        int16_t stereo[128];
        apu_decode_stereo_block(stereo,block);
        for (unsigned j=0;j<64;++j) zap[64*i+j]=stereo[j*2];
    }
    std::vector<int16_t> track(rate*miscast::durationMs/1000);
    for (const auto &strike:miscast::strikes) {
        unsigned start=rate*strike.ms/1000;
        for (unsigned i=0;i<rate*4/5 && i+start<track.size();++i) {
            float fade=1-i/(rate*.8f);
            track[start+i]+=int16_t(zap[i]*strike.strength*.75f*fade*fade);
        }
    }
    return track;
}

void game_audio_cast_regeneration(float effectsVolume) {
    static const auto line=castDialogue();
    static const auto lightning=castLightning();
    playWardrobeCue(wardrobeVoice,line,.55f*effectsVolume,32000,2);
    playWardrobeCue(vortexVoice,lightning,.15f*effectsVolume,44100);
}

extern "C" void game_audio_lake_select(float effectsVolume) {
    // Play once on menu confirmation. The films carry their own timed cues.
    static const auto whisper=game_audio_load_effect("media/crystal-lake/lake-whisper.wav");
    playWardrobeCue(vortexVoice,whisper,.32f*effectsVolume);
}

void game_audio_museum_door(float effectsVolume) {
    if (wardrobeVoice<0) return;
    static RevealTrack door{doorSound(), {}};
    if (effectsVolume<=0.f) door.stop(wardrobeVoice);
    else playWardrobeCue(wardrobeVoice,door.pcm,.55f*effectsVolume);
}

void game_audio_museum_reveal(float effectsVolume, float musicVolume) {
    const auto &cue = crownAudio();
    playWardrobeCue(wardrobeVoice, cue.effects.pcm, .60f*effectsVolume);
    playWardrobeCue(vortexVoice, cue.music.pcm, .38f*musicVolume);
}

void game_audio_stop_museum_reveal() {
    auto &cue = crownAudio();
    cue.effects.stop(wardrobeVoice);
    cue.music.stop(vortexVoice);
}

// Museum inspections and the wardrobe portal are mutually exclusive. Reuse
// the reserved Ash channel so a visit never consumes a campaign dialogue slot.
void game_audio_museum_recollection(unsigned id, float effectsVolume) {
    if (wardrobeVoice < 0) return;
    if (!id) {
        apu_mixer_stop(wardrobeVoice);
        return;
    }
    static const std::vector<int16_t> lines[] = {
        game_audio_load_effect("media/museum/payne.wav"),     // M3_ASH_24
        game_audio_load_effect("media/museum/eldridge.wav"),  // M4_ASH_44
        game_audio_load_effect("media/museum/trisha.wav"),    // M6_ASH_03B
    };
    if (id > std::size(lines)) return;
    const auto &line = lines[id-1];
    if (line.empty()) {
        std::fprintf(stderr, "[MUSEUM] Missing Ash recording %u\n", id);
        return;
    }
    playWardrobeCue(wardrobeVoice, line, .60f*effectsVolume);
    std::fprintf(stderr, "[MUSEUM] Ash recollection %u (%zu samples, gain %.2f)\n",
                 id, line.size(), .60f*effectsVolume);
}

// Real victories stay in the game mixer. The false finish and its answer
// are timed to the movie, so pausing or skipping it also stops the dialogue.
extern "C" void game_audio_lake_victory(int afterLightning, float effectsVolume) {
    if (wardrobeVoice < 0 || effectsVolume <= 0.f) return;
    const auto costume = recomp_debug_ash_costume();
    static constexpr const char *voices[] = {"ash", "ashley", "deadite"};
    const unsigned index = recomp_use_ashley_voice(costume) ? 1 : costume == ASH_DEADITE ? 2 : 0;
    const char *voice = voices[index];
    const char *cue = afterLightning ? "final" : "victory";
    static std::vector<int16_t> lines[2][std::size(voices)];
    auto &line = lines[afterLightning != 0][index];
    if (line.empty()) {
        const auto path = std::string("media/crystal-lake/") + cue + "-" + voice + ".wav";
        line = game_audio_load_effect(path.c_str());
        if (line.empty()) {
            std::fprintf(stderr, "[LAKE] Missing victory recording %s\n", path.c_str());
            return;
        }
    }
    playWardrobeCue(wardrobeVoice, line, .60f * effectsVolume);
    std::fprintf(stderr, "[LAKE] Ash %s (%s, %zu samples)\n", cue, voice, line.size());
}

void game_audio_portal_greeting(AshCostume costume, float effectsVolume) {
    static const auto ash = game_audio_load_effect("media/costumes/equip/vortex-ash.wav");
    static const auto ashley = game_audio_load_effect("media/costumes/equip/vortex-ashley.wav");
    playWardrobeCue(wardrobeVoice, recomp_use_ashley_voice(costume) ? ashley : ash,
                    .60f*effectsVolume, costume == ASH_DEADITE ? 21120 : 24000);
}

void game_audio_portal_yell(AshCostume costume, float effectsVolume) {
    static const auto ash = game_audio_load_effect("media/costumes/equip/vortex-caught-ash.wav");
    static const auto ashley = game_audio_load_effect("media/costumes/equip/vortex-caught-ashley.wav");
    playWardrobeCue(wardrobeVoice, recomp_use_ashley_voice(costume) ? ashley : ash,
                    .68f*effectsVolume, costume == ASH_DEADITE ? 21120 : 24000);
}

void game_audio_portal_swell(float effectsVolume) {
    static const auto swell = game_audio_load_effect("media/costumes/equip/vortex-open.wav");
    playWardrobeCue(vortexVoice, swell, .32f*effectsVolume);
}

void game_audio_play_costume(AshCostume costume, float effectsVolume) {
    static constexpr const char *files[] = {
        "original", "medieval", "deadite", "ashley", "crystal-lake", "elm-street", "s-mart",
        "the-king", "original", "medieval", "medieval"
    };
    static_assert(std::size(files) == ASH_COSTUME_COUNT);
    if (wardrobeVoice < 0 || unsigned(costume) >= std::size(files)) return;
    static std::array<std::vector<int16_t>, ASH_COSTUME_COUNT> cues;
    if (ashley_costume(costume) && !recomp_use_ashley_voice(costume)) costume = ASH_ORIGINAL;
    auto &cue = cues[costume];
    auto *voice = apu_mixer_get_voice(wardrobeVoice);
    int active = 0;
    apu_mixer_get_state(wardrobeVoice, nullptr, &active, nullptr);
    if (effectsVolume > 0 && active && voice->pcm_data == cue.data()) return;
    if (effectsVolume <= 0) { apu_mixer_stop(wardrobeVoice); return; }
    if (cue.empty()) {
        const auto path = std::string("media/costumes/equip/") + files[costume] + ".wav";
        cue = game_audio_load_effect(path.c_str());
        if (cue.empty()) return;
    }
    playWardrobeCue(wardrobeVoice,cue,.60f*effectsVolume);
}

// Neither the wardrobe nor the gallery is active in Survival. Use their two
// reserved channels so turning a leaf never steals a live enemy voice.
void game_audio_page_turn(float effectsVolume) {
    static const auto paper=game_audio_load_effect("media/page-flip-03.wav");
    playWardrobeCue(vortexVoice,paper,.76f*effectsVolume);
}

void game_audio_take_page(AshCostume costume, bool legendary, float effectsVolume) {
    // These short takes are already prepared from the player's voice banks.
    // Preserve the outfit voice setting and keep dialogue off the paper track.
    static unsigned next=0;
    const unsigned turn=next++;
    // Match Ash's page reactions to the quietest take ("Let's dance").
    // The portal recording runs about 6 dB hotter. Trim only its book use.
    const bool ashley=recomp_use_ashley_voice(costume);
    const float greeting=effectsVolume*(ashley ? 1.f : .51f);
    if (ashley || costume==ASH_DEADITE) {
        if (turn%2) game_audio_play_costume(costume,effectsVolume);
        else game_audio_portal_greeting(costume,greeting);
        return;
    }
    static bool hailed=false;
    if (legendary && !hailed) {
        game_audio_play_costume(ASH_MEDIEVAL,.75f*effectsVolume); // All hail the king.
        hailed=true;
        return;
    }
    hailed=false;
    switch (turn%3) {
        case 0: game_audio_portal_greeting(ASH_ORIGINAL,greeting); break;
        case 1: game_audio_play_costume(ASH_THE_KING,effectsVolume); break;
        case 2: game_audio_play_costume(ASH_ORIGINAL,.85f*effectsVolume); break;
    }
}

std::vector<GameAudioDevice> game_audio_devices() {
    std::vector<GameAudioDevice> result{{L"", L"System default", L""}};
    ComScope com;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) ||
        FAILED(devices->GetCount(&count))) return result;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> properties;
        LPWSTR id = nullptr;
        if (FAILED(devices->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &properties)) ||
            FAILED(device->GetId(&id))) continue;
        auto name = property(properties.Get(), PKEY_Device_FriendlyName);
        result.push_back({id, name.empty() ? id : name, property(properties.Get(), PKEY_AudioEndpoint_GUID)});
        CoTaskMemFree(id);
    }
    return result;
}

bool game_audio_select(const GameAudioDevice &device) {
    ComScope com;
    if (!xa2_select_output(device.id.empty() ? nullptr : device.id.c_str())) return false;
    std::lock_guard<std::mutex> lock(endpointLock);
    movieDeviceGuid = device.directSoundGuid;
    return true;
}

void game_audio_volume(float level, bool muted) {
    std::lock_guard<std::mutex> lock(gainLock);
    masterGain = muted ? 0.f : level * level;
    applyGain();
}

void game_audio_scene_gain(unsigned level) {
    std::lock_guard<std::mutex> lock(gainLock);
    if (level==sceneGain) return;
    sceneGain=level;
    applyGain();
}

void game_audio_focus_mute(bool mute) {
    std::lock_guard<std::mutex> lock(gainLock);
    if (mute == backgroundMute) return;
    backgroundMute = mute;
    applyGain();
}

extern "C" long game_audio_movie_volume() { return movieVolume.load(); }

extern "C" void game_audio_prepare_movie(IGraphBuilder *graph) {
    std::lock_guard<std::mutex> lock(endpointLock);
    if (movieDeviceGuid.empty()) return;
    ComPtr<ICreateDevEnum> enumerator;
    ComPtr<IEnumMoniker> devices;
    if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator))) ||
        enumerator->CreateClassEnumerator(CLSID_AudioRendererCategory, &devices, 0) != S_OK) return;
    ComPtr<IMoniker> moniker;
    while (devices->Next(1, moniker.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        ComPtr<IPropertyBag> bag;
        if (FAILED(moniker->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&bag)))) continue;
        VARIANT guid{};
        bool matches = SUCCEEDED(bag->Read(L"DSGuid", &guid, nullptr)) && guid.vt == VT_BSTR &&
                       guid.bstrVal && !_wcsicmp(movieDeviceGuid.c_str(), guid.bstrVal);
        VariantClear(&guid);
        if (!matches) continue;
        ComPtr<IBaseFilter> renderer;
        if (SUCCEEDED(moniker->BindToObject(nullptr, nullptr, IID_PPV_ARGS(&renderer))))
            graph->AddFilter(renderer.Get(), L"Game audio output");
        return;
    }
}

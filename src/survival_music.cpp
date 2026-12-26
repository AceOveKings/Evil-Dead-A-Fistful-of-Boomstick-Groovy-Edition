#include "survival_music.h"
#include "apu/apu.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <random>
#include <string>
#include <vector>

namespace {
using Samples = std::vector<int16_t>;
constexpr unsigned rate=48000, block=72, frames=64, fade=rate*2/5;
constexpr unsigned maxBytes=54000*60;
constexpr const char *banks[]={"L1_Fail","L2_Fail","L3_Bo_CS","L4_Fail","L5_BoCS1","L6_BoCS1"};
struct Cue {
    unsigned level;
    std::string name;
};

std::string folder(unsigned level) {
    return "game/MUSIC/Level"+std::to_string(level)+"/";
}

uint32_t word(const uint8_t *data) {
    uint32_t value;
    std::memcpy(&value,data,sizeof(value));
    return value;
}

// Read a complete cue from the player's imported disc. XMH lists the
// sections in playback order. A section can begin partway into a block.
Samples decode(const Cue &cue) {
    const auto dir=folder(cue.level);
    std::ifstream header(dir+cue.name+".xmh",std::ios::binary|std::ios::ate);
    std::ifstream bank(dir+banks[cue.level-1]+".xmb",std::ios::binary|std::ios::ate);
    const auto bytes=header.tellg(), bankBytes=bank.tellg();
    if (bytes<36 || bytes>8192 || bankBytes<=0) return {};
    std::vector<uint8_t> data(static_cast<size_t>(bytes));
    if (!header.seekg(0).read(reinterpret_cast<char*>(data.data()),data.size())) return {};
    const auto *h=data.data();
    const unsigned parts=word(h+4), count=word(h+12);
    if (word(h)!=1 || !parts || parts>64 || !count || count>64 ||
        data.size()<36+parts*56+count*12) return {};
    Samples pcm;
    std::vector<uint8_t> compressed;
    for (unsigned i=0;i<count;i++) {
        const auto *entry=h+36+parts*56+i*12;
        const unsigned index=word(entry), start=word(entry+4), size=word(entry+8);
        if (index>=parts || !size || size>maxBytes) return {};
        const auto *part=h+36+index*56;
        const unsigned base=word(part+24), length=word(part+28);
        if (word(part+32)!=0x00020069 || word(part+36)!=rate || word(part+44)!=0x00040048 ||
            length>maxBytes || uint64_t(base)+length>uint64_t(bankBytes) ||
            start<base || uint64_t(start)+size>uint64_t(base)+length) return {};
        // Round both endpoints relative to the predictor header, never to
        // the start of the bank. This also handles the short Level 4 cuts.
        const unsigned first=(start-base+block/2)/block;
        const unsigned last=(start-base+size+block/2)/block;
        if (last<=first || last*block>length) return {};
        const auto join=pcm.size();
        const unsigned n=last-first;
        if (join+n*frames*2>rate*2*60) return {};
        compressed.resize(n*block);
        if (!bank.seekg(base+first*block).read(reinterpret_cast<char*>(compressed.data()),compressed.size())) return {};
        pcm.resize(join+n*frames*2);
        for (unsigned j=0;j<n;++j)
            apu_decode_stereo_block(pcm.data()+join+j*frames*2,compressed.data()+j*block);
        // Remove isolated discontinuities at independently encoded sections.
        if (join) for (int ch=0;ch<2;ch++) {
            const int correction=pcm[join-2+ch]-pcm[join+ch];
            for (int j=0;j<64;j++) {
                auto &s=pcm[join+2*j+ch];
                s=int16_t(std::max(-32768,std::min(32767,int(s)+correction*(64-j)/64)));
            }
        }
    }
    if (pcm.size()<rate*2*4) return {};
    for (unsigned i=0;i<fade*2;++i) {
        auto &a=pcm[i], &b=pcm[pcm.size()-1-i];
        a=int16_t(int(a)*int(i/2)/int(fade));
        b=int16_t(int(b)*int(i/2)/int(fade));
    }
    return pcm;
}

struct Playlist {
    std::vector<Cue> order;
    std::mt19937 rng;
    unsigned remaining=0, lastLevel=0;
    std::string lastName;
    void reset(unsigned seed) {
        rng.seed(seed);
        order.clear();
        remaining=lastLevel=0;
        lastName.clear();
        for (unsigned level=1;level<=sizeof(banks)/sizeof(*banks);level++)
            for (const char *intensity : {"Lo","Mid","Hi"})
                for (char suffix='a';suffix<='g';suffix++) {
                    const std::string name="L"+std::to_string(level)+"_"+intensity+"_"+suffix;
                    if (std::ifstream(folder(level)+name+".xmh",std::ios::binary))
                        order.push_back({level,name});
                }
    }
    // Exhaust the bag before reshuffling. Prefer a different level's score
    // and never repeat the last track at a bag boundary.
    Cue take() {
        if (!remaining) {
            std::shuffle(order.begin(),order.end(),rng);
            remaining=unsigned(order.size());
        }
        unsigned pick=remaining-1;
        for (unsigned i=remaining;i>0;--i) {
            const auto &item=order[i-1];
            if (item.level!=lastLevel) {pick=i-1;break;}
            if (order[pick].name==lastName && item.name!=lastName) pick=i-1;
        }
        std::swap(order[--remaining],order[pick]);
        return order[remaining];
    }
};

struct Channel {
    int id=-1;
    Samples samples;
    void release() {
        if (id>=0) apu_mixer_free_voice(id);
        id=-1;
        Samples{}.swap(samples);
    }
    bool open() {
        static const int16_t silent[2]{};
        id=apu_mixer_alloc_voice();
        if (id<0) return false;
        // A non-null PCM buffer reserves the stopped voice between tracks.
        auto *voice=apu_mixer_get_voice(id);
        voice->pcm_data=silent;
        voice->pcm_bytes=sizeof(silent);
        voice->num_channels=2;
        voice->sample_rate=rate;
        return true;
    }
    void start(Samples &&next, float gain) {
        apu_mixer_stop(id);
        samples=std::move(next);
        auto *voice=apu_mixer_get_voice(id);
        voice->pcm_data=samples.data();
        voice->pcm_bytes=uint32_t(samples.size()*sizeof(int16_t));
        voice->volume=gain;
        apu_mixer_set_position(id,0);
        apu_mixer_play(id,0);
    }
    bool ending() const {
        uint32_t bytes=0;
        int active=0;
        apu_mixer_get_state(id,&bytes,&active,nullptr);
        return !active || bytes/sizeof(int16_t)+fade*2>=samples.size();
    }
};

struct Player {
    Playlist music;
    Channel channels[2];
    unsigned current=0;
    std::future<Samples> pending;
    bool playing=false;
    float gain=0.f;
    void preload() {
        const auto cue=music.take();
        try {
            pending=std::async(std::launch::async,decode,cue);
        } catch (const std::system_error &) {
            // If no worker can be started, hand control back to the game.
            stop();
        }
    }
    void stop() {
        if (pending.valid()) {pending.wait();pending={};}
        for (auto &channel : channels) channel.release();
        playing=false;
    }
    bool update(unsigned volume,bool paused) {
        if (!playing) return false;
        const float target=std::min(1.f,volume/254.f)*(paused?.07f:.20f);
        if (target!=gain) {
            gain=target;
            for (auto &channel : channels) apu_mixer_set_volume(channel.id,gain);
        }
        if (pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready ||
            !channels[current].ending()) return true;
        Samples pcm;
        try {pcm=pending.get();} catch (const std::exception &) {}
        const auto &cue=music.order[music.remaining];
        if (pcm.empty()) {
            // Remove a missing or invalid cue for this run only.
            music.order.erase(music.order.begin()+music.remaining);
            if (music.order.empty()) {stop();return false;}
        } else {
            music.lastLevel=cue.level;
            music.lastName=cue.name;
            current^=1;
            channels[current].start(std::move(pcm),gain);
        }
        preload();
        return playing;
    }
};
Player player;
}

extern "C" void survival_music_start(unsigned seed) {
    player.stop();
    apu_set_low_latency(1);
    player.music.reset(seed);
    if (player.music.order.empty()) return;
    for (auto &channel : player.channels) if (!channel.open()) {player.stop();return;}
    player.playing=true;
    player.preload();
}

extern "C" int survival_music_step(unsigned volume,int paused) {
    return player.update(volume,paused!=0);
}

extern "C" void survival_music_stop() {
    player.stop();
    apu_set_low_latency(0);
}

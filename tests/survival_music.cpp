// Synthetic cues and a controllable mixer exercise playback without a game import.
#include "../src/survival_music.cpp"
#include <filesystem>
#include <thread>

namespace fs = std::filesystem;
namespace {
APUMixerVoice fake[2]{};
unsigned limit=2, used=0, starts=0;
bool low=false;
uint32_t position[2]{};
constexpr unsigned sizeBytes=4000*block;

struct Fixture {
    fs::path old=fs::current_path(), work=fs::temp_directory_path()/
        ("survival-audio-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() {
        if (!fs::create_directory(work)) throw std::runtime_error("occupied test folder");
        fs::current_path(work);
    }
    ~Fixture() {
        survival_music_stop();
        fs::current_path(old);
        fs::remove_all(work);
    }
};

void fixture(unsigned level,const char *name,unsigned length=sizeBytes) {
    const auto dir=folder(level);
    fs::create_directories(dir);
    std::ofstream(dir+banks[level-1]+".xmb",std::ios::binary).seekp(sizeBytes-1).put(0);
    uint32_t h[26]{};
    h[0]=h[1]=h[3]=1;
    h[16]=sizeBytes;
    h[17]=0x20069;
    h[18]=rate;
    h[20]=0x40048;
    h[25]=length;
    std::ofstream(dir+name+".xmh",std::ios::binary).write(reinterpret_cast<char*>(h),sizeof h);
}

bool waitStart() {
    auto before=starts;
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while (std::chrono::steady_clock::now()<until && survival_music_step(254,0)) {
        if (before!=starts) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
}

extern "C" {
int apu_mixer_alloc_voice() {return used<limit?int(used++):-1;}
void apu_mixer_free_voice(int i) {--used; fake[i]={};}
APUMixerVoice *apu_mixer_get_voice(int i) {return fake+i;}
void apu_mixer_set_volume(int i,float gain) {fake[i].volume=gain;}
void apu_mixer_stop(int i) {fake[i].active=0;}
void apu_mixer_play(int i,int loop) {fake[i].active=1;fake[i].looping=loop;++starts;}
int apu_mixer_set_position(int i,uint32_t pos) {position[i]=pos;return 1;}
void apu_mixer_get_state(int i,uint32_t *pos,int *active,int *) {
    *pos=position[i]; *active=fake[i].active;
}
void apu_set_low_latency(int v) {low=v!=0;}
void apu_decode_stereo_block(int16_t *out,const uint8_t *) {std::fill_n(out,128,4096);}
}

#define CHECK(x) do {if (!(x)) {std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x);return 1;}} while (0)

int main() {
    Fixture scratch;
    survival_music_start(42);
    CHECK(low && !survival_music_step(254,0) && !used);
    fixture(1,"L1_Hi_a",sizeBytes+block);
    CHECK(decode({1,"L1_Hi_a"}).empty());
    survival_music_start(1);
    CHECK(!waitStart() && !used);
    fixture(1,"L1_Hi_a");
    fixture(1,"L1_Lo_b");
    fixture(3,"L3_Mid_c");
    fixture(3,"L3_Fail");
    Playlist p;
    p.reset(17);
    CHECK(p.order.size()==3);
    for (int n=0;n<12;++n) {
        std::vector<std::string> bag;
        for (int i=0;i<3;++i) {
            const Cue c=p.take();
            CHECK(c.name!=p.lastName && std::find(bag.begin(),bag.end(),c.name)==bag.end());
            bag.push_back(c.name);
            p.lastName=c.name;
            p.lastLevel=c.level;
        }
    }
    limit=1;
    survival_music_start(71);
    CHECK(!used && !survival_music_step(254,0));
    limit=2;
    survival_music_start(3);
    CHECK(used==2 && waitStart());
    const auto a=player.current;
    const auto first=player.music.lastName;
    CHECK(fake[a].active && !fake[a].looping && fake[a].volume==.20f);
    CHECK(fake[a].sample_rate==rate && fake[a].pcm_bytes==4000*frames*4);
    const auto *pcm=fake[a].pcm_data;
    CHECK(!pcm[0] && pcm[2*fade]==4096 && !pcm[4000*frames*2-1]);
    CHECK(survival_music_step(254,1) && fake[a].volume==.07f);
    CHECK(survival_music_step(0,0) && !fake[a].volume);
    player.pending.wait();
    position[a]=fake[a].pcm_bytes-4*(fade+1);
    CHECK(survival_music_step(254,0) && starts==1);
    position[a]+=4;
    CHECK(waitStart() && player.current!=a && player.music.lastName!=first);
    fake[player.current].active=0;
    CHECK(waitStart() && starts==3 && player.current==a && position[a]==0);
    survival_music_stop();
    CHECK(!low && !used && !survival_music_step(254,0));
    return 0;
}

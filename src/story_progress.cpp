#include "story_progress.h"
#include "boss_rush.h"
#include "survival.h"
#include "dialogue_audio.h"
#include "achievements.h"
#include "game_audio_options.h"
#include "platform/host_time.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" ptrdiff_t xbox_GetMemoryOffset(void);

namespace {
struct Chapter {
    unsigned sequence, map;
    const char *name;
    const char *healthLocation=nullptr, *manaLocation=nullptr;
};
constexpr Chapter chapters[] = {
    {1,0,"Dearborn Outskirts"},
    {2,1,"Downtown Dearborn","Alcove near the police station","TV station lot, behind the Jeep"},
    {3,2,"Nathaniel Payne Museum","Ground floor, locker room","Upstairs, end of the west wing"},
    {4,10,"Payne's Temple"},
    {6,3,"Colonial Dearborn","Between houses up the hill","Behind the fence by the barn"},
    {7,4,"Civil War Dearborn","Right of the fort, by the cannon","Right of the fort, near the sword"},
    {8,11,"Civil War Showdown"}, {9,5,"Evil Dearborn"}, {10,12,"Queen's Lair"}
};
constexpr unsigned chapterCount = sizeof(chapters)/sizeof(chapters[0]);
constexpr unsigned retailVersion = 0x023c03f7;
constexpr unsigned retryBuffer = 0x160aae0;
template<class T> T &ram(unsigned va) { return *reinterpret_cast<T *>(xbox_GetMemoryOffset()+va); }
using Bytes = std::vector<unsigned char>;
std::wstring folder;
Bytes recovery, staged, entryLoadout, replayCheckpoint;
struct LegacyKit { Bytes packet; ULONGLONG modified=0; };
std::array<LegacyKit,chapterCount> legacyKits;
const Bytes *replayKit=nullptr;
unsigned reached = 1;
int requested = -1, active = -1, savedTier = -1;
bool requestedRecovery = false, replay = false, armed = false;
static bool museumRequested;
static std::atomic<bool> museumActive{false};
ULONGLONG eligibleSince = 0, retryAfter = 0;
std::atomic<ULONGLONG> noticeUntil{0};
std::atomic<bool> replayNotice{false};
std::atomic<bool> skipping{false};
constexpr ULONGLONG skipHoldMs=450, hintRiseMs=160, hintStayMs=2200, hintFallMs=320;

// Input and HUD snapshots share the frontend lock. The presenter samples these
// timestamps at display time, including between guest simulation ticks.
struct SkipHint {
    bool scene=false, completed=false;
    unsigned button=0, blocked=0;
    ULONGLONG riseAt=0, visibleUntil=0, holdAt=0;
    float from=0;

    float opacity(ULONGLONG now) const {
        if (!visibleUntil) return 0;
        auto ramp = [now](ULONGLONG at, ULONGLONG duration) {
            const float t = float(std::min(duration, now > at ? now-at : 0ull)) / float(duration);
            return t*t*(3.f-2.f*t);
        };
        return (from + (1.f-from)*ramp(riseAt,hintRiseMs)) * (1.f-ramp(visibleUntil,hintFallMs));
    }
    void reveal(ULONGLONG now) {
        if (!visibleUntil || now >= visibleUntil) {
            from=opacity(now);
            riseAt=now;
        }
        visibleUntil=now+hintStayMs;
    }
} skipHint;
std::atomic<ULONGLONG> fadeOutAt{0}, fadeInAt{0};
constexpr ULONGLONG fadeOutMs=140, fadeInMs=180;
ULONGLONG sceneTimeMs() { return xbox_HostNowNs()/1000000ull; }


unsigned word(const void *data, size_t at) {
    unsigned value;
    memcpy(&value, static_cast<const unsigned char *>(data)+at, sizeof(value));
    return value;
}
int indexOf(unsigned sequence) {
    for (unsigned i=0; i<chapterCount; ++i) if (chapters[i].sequence == sequence) return int(i);
    return -1;
}
int currentChapter() {
    if (!(ram<unsigned>(0x1634bf8)&0x80) || (ram<unsigned>(0x165a08c)&1)) return -1;
    int index = indexOf(ram<unsigned>(0x160f64));
    return index >= 0 && chapters[index].map == ram<unsigned>(0x163c6dc) ? index : -1;
}
// During possession both the player and camera follow a Deadite. The native
// world save keeps the camera target and Ash's fade flag, but the spell
// controller (0x71530) starts idle on load. Only slot zero is Ash's body.
constexpr unsigned actorFade = 0x400u;
// A type-6 cinematic cue hides Ash during his arrival. Its normal reveal
// runs on the actor clock, which is not advanced by the cutscene skip loop.
std::atomic<unsigned> arrivalActor{0};
unsigned ashBody() {
    const unsigned actors=ram<unsigned>(0x16d814);
    return actors>=0x80000000u && actors<=0x83fffe00u ? actors+0x68 : 0;
}
bool possessing() {
    const unsigned controller=ram<unsigned>(0x161acc);
    return controller && ram<unsigned>(controller)!=0;
}
// The retail packet starts with its logical byte length. Native save slots also
// contain padding and dashboard metadata beyond this packet.
int packetChecksum(const void *data,unsigned size) {
    const auto *p=static_cast<const signed char *>(data);
    int checksum=0;
    for (unsigned i=0;i<size;++i) if (i<20 || i>=24) checksum^=p[i];
    return checksum;
}
unsigned validPacket(const void *data, size_t available) {
    if (!data || available < 0x430 || word(data,4) != retailVersion) return 0;
    unsigned size = word(data,0);
    if (size < 0x430 || size > STORY_SAVE_CAPACITY || size > available || (size&15)) return 0;
    return unsigned(packetChecksum(data,size)) == word(data,20) ? size : 0;
}
bool readFile(const std::wstring &path, Bytes &out) {
    HANDLE file = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(file,nullptr), actual=0;
    bool ok = size > 0 && size <= STORY_SAVE_CAPACITY+256;
    if (ok) {
        out.resize(size);
        ok = ReadFile(file,out.data(),size,&actual,nullptr) && actual == size;
    }
    CloseHandle(file);
    if (!ok) out.clear();
    return ok;
}
bool writeFile(const std::wstring &name,const void *data,DWORD size) {
    if (folder.empty()) return false;
    const auto dest = folder + name;
    const auto tmp = dest + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD actual=0;
    bool ok = WriteFile(file,data,size,&actual,nullptr) && actual==size && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok) ok = MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}
std::wstring entryName(unsigned index) { return L"chapter-"+std::to_wstring(index+1)+L".entry"; }
unsigned fingerprint(const unsigned char *data, unsigned size) {
    unsigned hash=2166136261u;
    for (unsigned i=0; i<size; ++i) hash=(hash ^ data[i])*16777619u;
    return hash;
}
// A separate trailer detects partial writes and corruption beyond the retail XOR.
bool writeRecord(const std::wstring &name, const void *data, unsigned size) {
    const auto *p = static_cast<const unsigned char *>(data);
    Bytes record(p,p+size);
    unsigned tag[] = {0x31504445u, fingerprint(p,size)};
    record.insert(record.end(),reinterpret_cast<unsigned char *>(tag),reinterpret_cast<unsigned char *>(tag+2));
    return writeFile(name,record.data(),DWORD(record.size()));
}
bool readRecord(const std::wstring &name, Bytes &out, bool world) {
    Bytes record;
    if (!readFile(folder+name,record)) return false;
    unsigned size = validPacket(record.data(),record.size());
    if (!size || size+8 != record.size() || word(record.data(),size)!=0x31504445u ||
        fingerprint(record.data(),size)!=word(record.data(),size+4) || indexOf(word(record.data(),8))<0 ||
        bool(word(record.data(),12)&1)!=world) return false;
    record.resize(size);
    out.swap(record);
    return true;
}
void learn(unsigned count) {
    if (count <= reached || count > chapterCount) return;
    reached = count;
    writeFile(L"chapters.dat",&count,sizeof(count));
}
int journalTier() {
    unsigned count=ram<uint8_t>(0x163d2a0), done=0;
    if (count>32) return -1;
    for (unsigned i=0; i<count; ++i) if (ram<uint16_t>(0x163d2c2+2*i)&0x8000) ++done;
    return int(done/3);
}
// Locate the native spell block past the actor, camera and mission-script tables.
// Check each variable span before copying gear from an older token save.
size_t spellOffset(const void *packet,unsigned size) {
    auto align16=[](uint64_t n) { return (n+15)&~uint64_t(15); };
    const size_t actors=0x430;
    if (size<actors+20) return 0;
    uint64_t end=actors+20;
    const unsigned stride[]={36,32,44,8,4};
    for (unsigned i=0;i<5;++i) end+=uint64_t(word(packet,actors+4*i))*stride[i];
    uint64_t missions=align16(end)+0x150;
    if (missions+8>size) return 0;
    end=missions+8+uint64_t(word(packet,size_t(missions)))*12+uint64_t(word(packet,size_t(missions)+4))*92;
    uint64_t spells=align16(end);
    return spells+0x3c<=size ? size_t(spells) : 0;
}
// A profile checklist, independent of the loadout in any one save. Each
// EDMap2..5 has one of each. Chapter Select can supply higher starting
// meters, so only the pickup callbacks can add a new find during play.
namespace vessels {
constexpr unsigned health=302, mana=372;
constexpr unsigned all=0xff, version=0x31534556; // VES1
constexpr auto file=L"vessels.dat";
unsigned found=0, unknown=0;
unsigned mask(int chapter) {
    if (chapter<0 || unsigned(chapter)>=chapterCount) return 0;
    const unsigned map=chapters[chapter].map;
    return map>=1 && map<=4 ? 3u<<(2*(map-1)) : 0;
}
unsigned flag(unsigned item,unsigned pair) {
    if (item==health) return pair&0x55;
    if (item==mana) return pair&0xaa;
    return 0;
}
void store() {
    unsigned record[]={version,found,unknown,0};
    record[3]=fingerprint(reinterpret_cast<const unsigned char *>(record),12);
    if (!writeFile(file,record,sizeof(record)))
        fprintf(stderr,"[STORY] Could not save the vessel checklist.\n");
}
struct History {
    unsigned collected=0, present=0;
    void inspect(const Bytes &packet);
    void compareEntries(unsigned gaps);
};
void load(History history) {
    found=unknown=0;
    Bytes data;
    bool valid=false;
    if (readFile(folder+file,data) && data.size()==16 && word(data.data(),0)==version &&
        word(data.data(),12)==fingerprint(data.data(),12)) {
        const unsigned saved=word(data.data(),4), uncertain=word(data.data(),8);
        if (!((saved|uncertain)&~all) && !(saved&uncertain)) {
            found=saved;
            unknown=uncertain;
            valid=true;
        }
    }
    if (!valid) for (unsigned i=0;i<reached;++i) unknown|=mask(i);
    // An early token save may still show an item collected later in the chapter.
    history.compareEntries(unknown & ~history.collected);
    if (!valid || (history.collected&~found) || (unknown&history.present)) {
        found|=history.collected;
        unknown&=~(history.present|found);
        store();
    }
}
// Pre-checklist world saves contain the remaining pickups (0x78760).
// An empty table or an incomplete save is not proof of a pickup.
void History::inspect(const Bytes &packet) {
    if (packet.empty()) return;
    const auto *p=packet.data();
    const unsigned size=validPacket(p,packet.size());
    if (!size || !(word(p,12)&1)) return;
    const unsigned pair=mask(indexOf(word(p,8)));
    const size_t spells=spellOffset(p,size);
    if (!pair || !spells) return;
    const unsigned count=word(p,0x434);
    // The serializer writes 44-byte objects, then actors, then pickups.
    const uint64_t start=0x444+uint64_t(word(p,0x438))*44+uint64_t(word(p,0x430))*36;
    if (!count || count>100 || start+32*count>size) return;
    unsigned left=0;
    for (unsigned i=0;i<count;++i)
        left|=flag(word(p,size_t(start)+32*i+4)&0xffff,pair);
    float maxMana;
    memcpy(&maxMana,p+spells+4,sizeof(maxMana));
    const unsigned maxHealth=word(p,0x42c)&0xffff;
    if (maxHealth>=1000 && maxHealth<=1600) collected|=flag(health,pair)&~left;
    if (maxMana>=120.f && maxMana<=200.f) collected|=flag(mana,pair)&~left;
    present|=left;
}
}
// The clear record contains no world state, journal, inventory items or actor data.
// Native slots and checkpoints contain the playable loadout as usual. Two unused
// alignment words distinguish what this run has actually found from inherited gear.
namespace plus {
constexpr unsigned bit(unsigned id) { return 1u<<id; }
constexpr unsigned weapons[]={2,4,5,6,7,8,9,11,12,13,15,17,18,19,22,23,24,25,26};
constexpr unsigned completedArsenal[]={2,7,9,12,13,17,18,19,22,24,25,26};
constexpr unsigned spellMask=0xfffu;
constexpr unsigned allowed() {
    unsigned mask=0;
    for (auto id:weapons) mask|=bit(id);
    return mask;
}
constexpr bool weapon(unsigned id) { return id<27 && (allowed()&bit(id)); }
struct Kit {
    uint32_t version=0x31474e45, gear=0, spells=0;
    uint32_t ammo[18]{};
    uint32_t check=0;
};
struct Progress {
    bool playing=false;
    unsigned found=0, learned=0;
};
Kit cleared;
Progress run;
// The menu renderer also reads the campaign clear while drawing hidden rewards.
std::atomic<bool> unlocked{false};
bool requested=false, pending=false;
Bytes checkpoint;
unsigned digest(const Kit &kit) {
    return fingerprint(reinterpret_cast<const unsigned char *>(&kit),offsetof(Kit,check));
}
void remember(Kit kit) {
    kit.check=digest(kit);
    cleared=kit;
    unlocked=true;
    writeFile(L"new-game-plus.dat",&kit,sizeof(kit));
}
bool loadClear() {
    Bytes data;
    if (!readFile(folder+L"new-game-plus.dat",data) || data.size()!=sizeof(Kit)) return false;
    Kit kit;
    memcpy(&kit,data.data(),sizeof(kit));
    if (kit.version!=Kit{}.version || kit.check!=digest(kit) || (kit.gear&~allowed()) ||
        (kit.spells&~spellMask) || !kit.gear) return false;
    cleared=kit;
    return true;
}
constexpr unsigned header=0x4e471000u, gearTag=0xa8000000u;
Progress readProgress(const void *data,unsigned size) {
    if (size<0x430 || (word(data,0x1c)&~spellMask)!=header) return {};
    size_t offset=spellOffset(data,size);
    if (!offset || offset+0x40>size) return {};
    unsigned gear=word(data,offset+0x3c);
    if ((gear&~allowed())!=gearTag) return {};
    return {true,gear&allowed(),word(data,0x1c)&spellMask};
}
bool tagged(const Bytes &data) {
    return !data.empty() && readProgress(data.data(),word(data.data(),0)).playing;
}
unsigned &owned(unsigned id) { return ram<unsigned>(0x1603dc0+4*id); }
unsigned &learned(unsigned id) { return ram<unsigned>(0x16041e4+4*id); }
int16_t &reserve(unsigned a) { return ram<int16_t>(0x163604+16*a); }
int16_t &loaded(unsigned a) { return ram<int16_t>(0x163606+16*a); }
unsigned amount(int value) { return unsigned(std::max(0,std::min(value,9999))); }
Kit snapshot(const void *packet=nullptr) {
    Kit kit;
    size_t spells=packet ? spellOffset(packet,word(packet,0)) : 0;
    for (unsigned id:weapons)
        if ((packet ? word(packet,0x22c+4*id) : owned(id))==1) kit.gear|=bit(id);
    for (unsigned i=0;i<12;++i)
        if ((packet ? spells && word(packet,spells+8+4*i)==1 : learned(i)==1)) kit.spells|=bit(i);
    for (unsigned a=1;a<18;++a)
        kit.ammo[a]=packet ? amount(int16_t(word(packet,0x39c+4*a))+int16_t(word(packet,0x3e4+4*a))) :
                             amount(int(reserve(a))+loaded(a));
    return kit;
}
// Existing profiles predate the clear record. Prefer a verified late-game slot
// over the entry for that chapter. A chapter unlock alone never proves victory.
void initialize(const std::bitset<achievements::count> &earned,const Bytes &ending) {
    run={}; requested=pending=false;
    checkpoint.clear();
    if (readRecord(L"plus-checkpoint.dat",checkpoint,true) && !tagged(checkpoint)) checkpoint.clear();
    unlocked=loadClear();
    if (unlocked || (!earned[8] && ending.empty())) return;
    Kit kit;
    if (!ending.empty()) kit=snapshot(ending.data());
    for (int i=chapterCount-1; i>=0 && !kit.gear; --i) {
        Bytes entry;
        if (!legacyKits[i].packet.empty()) kit=snapshot(legacyKits[i].packet.data());
        else if (!recovery.empty() && word(recovery.data(),8)==chapters[i].sequence)
            kit=snapshot(recovery.data());
        else if (readRecord(entryName(i),entry,false) && word(entry.data(),8)==chapters[i].sequence && !tagged(entry))
            kit=snapshot(entry.data());
    }
    if (earned[14]) for (unsigned id:completedArsenal) kit.gear|=bit(id);
    if (earned[15]) kit.spells=spellMask;
    if (!kit.gear) kit.gear=bit(15)|bit(4);
    remember(kit);
}
// A later tier stands in for the basic model once its story event fires.
// The shotgun skips slot 16, which is not a player upgrade.
unsigned best(unsigned id,const Kit *kit=nullptr) {
    unsigned last=id;
    if (id>=4 && id<7) last=7;
    else if (id==8 || id==11 || id==23) last=id+1;
    else if (id==15) last=17;
    while (last>id) {
        if (weapon(last) && (kit ? (kit->gear&bit(last))!=0 : owned(last)==1)) return last;
        --last;
    }
    return id;
}
void normalize() {
    for (unsigned id:weapons) {
        const unsigned replacement=best(id);
        if (replacement==id) continue;
        owned(id)=0;
        for (unsigned slot:{0x16040a4u,0x16040a8u,0x16040acu})
            if (ram<unsigned>(slot)==id) ram<unsigned>(slot)=replacement;
    }
}
unsigned ammoType(unsigned id) {
    switch(id) {
    case 12: return 10;
    case 13: return 4;
    case 15: case 17: return 1;
    case 18: return 11;
    case 19: case 22: return 13;
    case 23: case 24: return 16;
    case 25: return 7;
    case 26: return 14;
    default: return 0;
    }
}
void apply(const Kit &kit) {
    for (unsigned id:weapons) {
        if (!(kit.gear&bit(id))) continue;
        owned(id)=1;
        ram<int16_t>(0x1603e54+16*id)=0;
    }
    normalize();
    const unsigned saw=best(4);
    if (owned(saw)==1 && ram<unsigned>(0x16040a8)<=1) ram<unsigned>(0x16040a8)=saw;
    // Preserve the fresh game's starter ammo as a floor. Split each pool only
    // once, even if a throwable and a launcher share it.
    for (unsigned a=1;a<18;++a) {
        unsigned clip=0;
        for (unsigned id:weapons)
            if (owned(id)==1 && ammoType(id)==a)
                clip=std::max(clip,std::min(999u,ram<unsigned>(0x162aa4+80*id)));
        unsigned total=std::max(amount(reserve(a)+loaded(a)),std::min(9999u,kit.ammo[a]));
        if (clip) total=std::max(total,clip);
        if (!total) continue;
        ram<unsigned>(0x163600+16*a)=1;
        loaded(a)=int16_t(std::min(total,clip));
        reserve(a)=int16_t(total-loaded(a));
    }
    for (unsigned i=0;i<12;++i) if (kit.spells&bit(i)) learned(i)=1;
    if (kit.spells) {
        float &capacity=ram<float>(0x16041c4);
        capacity=std::max(100.f,capacity);
        ram<float>(0x16041c0)=capacity;
    }
    ram<unsigned>(0x16388ac)=1;
}
} // namespace plus

// A campaign entry records the meters before playing the map. Compare it
// only with the very next entry. A single later loadout (especially Evil
// Dearborn's full meters) cannot say where a vessel was picked up.
void vessels::History::compareEntries(unsigned gaps) {
    struct Meters { unsigned health; float mana; FILETIME time; };
    auto read=[](unsigned index,Meters &out) {
        Bytes packet;
        const auto name=entryName(index);
        WIN32_FILE_ATTRIBUTE_DATA attrs{};
        if (!readRecord(name,packet,false) || word(packet.data(),8)!=chapters[index].sequence ||
            plus::tagged(packet) || !GetFileAttributesExW((folder+name).c_str(),GetFileExInfoStandard,&attrs))
            return false;
        const size_t spells=spellOffset(packet.data(),unsigned(packet.size()));
        if (!spells) return false;
        out.health=word(packet.data(),0x42c)&0xffff;
        memcpy(&out.mana,packet.data()+spells+4,sizeof(out.mana));
        out.time=attrs.ftLastWriteTime;
        return true;
    };
    for (unsigned i=0;i+1<reached && gaps;++i) {
        const unsigned missing=gaps&mask(i);
        if (!missing) continue;
        Meters before{},after{};
        if (!read(i,before) || !read(i+1,after) || CompareFileTime(&before.time,&after.time)>0) continue;
        // At most one vessel of each type per map. Reject unrelated or
        // out-of-order snapshots instead of turning a reset into a miss.
        const unsigned prior=chapters[i].map-1;
        if (before.health<800 || before.health>800+prior*200 || before.health%200 ||
            !(before.mana>=100 && before.mana<=100+prior*20) || std::fmod(before.mana,20.f)!=0 ||
            (after.health!=before.health && after.health!=before.health+200) ||
            (after.mana!=before.mana && after.mana!=before.mana+20)) continue;
        if (after.health>before.health) collected|=flag(health,missing);
        if (after.mana>before.mana) collected|=flag(mana,missing);
        present|=missing&~collected;
        gaps&=~missing;
    }
}

// Boss Rush uses the story loader for its actors and mission scripts. Keep
// the run separate from replay, New Game+ and the game's six arcade tables.
namespace rush {
constexpr int route[]={3,6,8};
constexpr const char *names[]={"Nathaniel Payne","Eldridge","Trisha"};
constexpr unsigned count=unsigned(std::size(route));
static_assert(std::size(names)==count && chapters[route[0]].map==10 &&
              chapters[route[1]].map==11 && chapters[route[2]].map==12);
// Map scripts own the arena, actors and mission flags. Only actual resources
// travel to the next fight. Keep empty clips and depleted pools empty.
struct Supplies {
    struct Ammo { unsigned enabled; int16_t reserve, loaded; };
    Ammo ammo[18]{};
    unsigned weapons=0, spells=0;
    unsigned primary=0, secondary=0, previous=0;
    int16_t health=0;
    float energy=0;
    uint8_t kits=0;
};
enum class Phase { idle, queued, fighting, cleared, defeated };
struct Run {
    Phase phase=Phase::idle;
    unsigned index=0, split[count]{};
    double elapsed=0;
    bool results=false, record=false, assisted=false, hurt=false;
    int lastHealth=-1;
    Supplies supplies;
    bool placed=false;
} run;
constexpr auto bestFile=L"boss-rush.dat";
constexpr unsigned maxTime=24*60*60*100;
unsigned bestTime=0;
void reset() {
    run={}; bestTime=0;
    Bytes bytes;
    if (readFile(folder+bestFile,bytes) && bytes.size()==12 && word(bytes.data(),0)==0x31525342 &&
        word(bytes.data(),8)==fingerprint(bytes.data(),8) && word(bytes.data(),4)<maxTime)
        bestTime=word(bytes.data(),4);
}
void queue() {
    staged.clear(); replayKit=nullptr;
    requestedRecovery=museumRequested=plus::requested=false;
    requested=route[run.index];
    run.lastHealth=-1;
    run.placed=false;
    run.phase=Phase::queued;
}
unsigned timeNow() { return unsigned(std::min(double(maxTime),run.elapsed*100+.5)); }
// A verified clear still counts if the clock failed. Never use an
// incomplete set of splits for a personal best or a timed achievement.
unsigned rankedTime() {
    unsigned previous=0;
    for (unsigned split:run.split) {
        if (split<=previous || split>=maxTime) return 0;
        previous=split;
    }
    return previous;
}
unsigned player() {
    const unsigned ash=ashBody();
    return ash ? ash : ram<unsigned>(0x1619bdc);
}
void capture() {
    auto &s=run.supplies;
    const auto kit=plus::snapshot();
    s.weapons=kit.gear;
    s.spells=kit.spells;
    for (unsigned a=1;a<std::size(s.ammo);++a)
        s.ammo[a]={ram<unsigned>(0x163600+16*a),plus::reserve(a),plus::loaded(a)};
    s.primary=ram<unsigned>(0x16040a4);
    s.secondary=ram<unsigned>(0x16040a8);
    s.previous=ram<unsigned>(0x16040ac);
    s.kits=ram<uint8_t>(0x1628d81);
    s.energy=ram<float>(0x16041c0);
    const unsigned ash=player();
    s.health=ash ? ram<int16_t>(ash+0x110) : int16_t(run.lastHealth);
}
void loadout() {
    if (run.index) {
        const auto &s=run.supplies;
        for (unsigned id:plus::weapons) {
            plus::owned(id)=(s.weapons&plus::bit(id))!=0;
            if (plus::owned(id)) ram<int16_t>(0x1603e54+16*id)=0;
        }
        for (unsigned i=0;i<12;++i) plus::learned(i)=(s.spells&plus::bit(i))!=0;
        for (unsigned a=1;a<std::size(s.ammo);++a) {
            ram<unsigned>(0x163600+16*a)=s.ammo[a].enabled;
            plus::reserve(a)=s.ammo[a].reserve;
            plus::loaded(a)=s.ammo[a].loaded;
        }
        ram<unsigned>(0x16040a4)=s.primary;
        ram<unsigned>(0x16040a8)=s.secondary;
        ram<unsigned>(0x16040ac)=s.previous;
        ram<uint8_t>(0x1628d81)=s.kits;
        ram<float>(0x16041c0)=s.energy;
        if (unsigned ash=player()) ram<int16_t>(ash+0x110)=s.health;
        ram<unsigned>(0x16388ac)=1;
        return;
    }
    // Only the opening fight and a fresh retry receive the starter kit.
    plus::Kit kit;
    for (unsigned id:{2u,4u,9u,13u,15u,18u,19u,24u,25u}) kit.gear|=plus::bit(id);
    kit.ammo[1]=48; kit.ammo[4]=60; kit.ammo[7]=100;
    kit.ammo[11]=120; kit.ammo[13]=8; kit.ammo[16]=100;
    kit.spells=plus::spellMask;
    plus::apply(kit);
    ram<unsigned>(0x16040a4)=ram<unsigned>(0x16040ac)=15;
    ram<unsigned>(0x16040a8)=4;
}
} // namespace rush

Bytes &retryPacket() {
    return replay ? replayCheckpoint : plus::run.playing ? plus::checkpoint : recovery;
}
void installPacket(const Bytes &packet) {
    auto *dest = &ram<unsigned char>(retryBuffer);
    memset(dest,0,STORY_SAVE_CAPACITY);
    memcpy(dest,packet.data(),packet.size());
}
}

extern "C" int boss_rush_active() {
    return rush::run.phase!=rush::Phase::idle;
}
extern "C" int boss_rush_request() {
    if (!story_plus_available() || boss_rush_active()) return 0;
    rush::run={};
    rush::queue();
    return 1;
}
extern "C" const BossRushPickup *boss_rush_pickups(unsigned *size) {
    using namespace rush;
    *size=0;
    if (run.phase!=Phase::fighting || run.placed || currentChapter()!=route[run.index]) return nullptr;
    // Fixed, single-use pickups on the walkable rings, clear of the start,
    // Payne's pit, the rail cars and barrels, and the Queen's crystals.
    constexpr unsigned health=370, shells=101, pistol=104, dynamite=113;
    static constexpr BossRushPickup drops[][4]={
        {{284,32,470,shells,8}, {383,32,521,health,1}, {468,32,363,pistol,12}, {321,32,305,health,1}},
        {{328,34.29f,379,shells,8}, {385,34.29f,504,health,1}, {462,34.29f,431,dynamite,2}, {397,34.29f,311,health,1}},
        {{331,32.93f,491,shells,8}, {277,32.93f,407,health,1}, {377,32.93f,320,pistol,12}, {449,32.93f,443,health,1}}
    };
    static_assert(std::size(drops)==count);
    run.placed=true;
    *size=unsigned(std::size(drops[0]));
    return drops[run.index];
}
extern "C" unsigned boss_rush_drop_count(unsigned item) {
    const unsigned total=ram<uint16_t>(0x1620e20);
    if (rush::run.phase!=rush::Phase::fighting || !rush::run.placed) return total;
    // Eldridge and Trisha replenish their own ammo when the player runs low.
    // Extra health and shell cases must not take up those drop slots.
    unsigned matching=0;
    for (unsigned i=0;i<100;++i) {
        unsigned slot=0x1620e24+0x104*i;
        if (ram<unsigned>(slot) && ram<uint16_t>(slot+0xec)==item) ++matching;
    }
    return matching;
}
extern "C" int boss_rush_damage(int damage) {
    // Retail has already checked shields, invulnerability and contact.
    if (damage<=0 || rush::run.phase!=rush::Phase::fighting) return damage;
    rush::run.hurt=true;
    return std::min(32767,damage+(damage+1)/2);
}
extern "C" void boss_rush_tick(float step,int controlled,int assisted,int health) {
    using namespace rush;
    if (run.phase!=Phase::fighting) return;
    if (assisted) run.assisted=true;
    if (!controlled || ram<unsigned>(0x16d5d0)!=1 || ram<unsigned>(0x1609e20) ||
        ram<unsigned>(0x163d21c) || ram<unsigned>(0x163d210)) return;
    if (run.lastHealth>=0 && health<run.lastHealth) run.hurt=true;
    run.lastHealth=health;
    // One step is 1/30 s. Count simulated play, never presentation frames.
    if (step>0 && step<=8.f) run.elapsed+=step/30.;
}
extern "C" int boss_rush_clear(unsigned chapter) {
    using namespace rush;
    if (!boss_rush_active()) return 0;
    // Only a real map-clear callback from the expected arena advances a run.
    if (run.phase==Phase::fighting && chapter==unsigned(route[run.index]+1) &&
        currentChapter()==route[run.index]) {
        if (run.index+1<count) capture();
        run.phase=Phase::cleared;
    }
    return 1; // consume duplicate callbacks without awarding story progress
}
extern "C" void boss_rush_defeat() {
    if (boss_rush_active()) rush::run.phase=rush::Phase::defeated;
}
extern "C" int boss_rush_leave() {
    using namespace rush;
    if (run.phase==Phase::idle || run.phase==Phase::queued) return 0;
    // Consume the retail advance bit before it can play a campaign movie,
    // offer a save or advance to a non-boss chapter. Pause / Quit just exits.
    const bool advance=ram<unsigned>(0x16d930)!=0;
    ram<unsigned>(0x16d930)=0;
    if (advance && run.phase==Phase::cleared) {
        run.split[run.index]=timeNow();
        if (++run.index<count) {
            queue();
            return story_begin_requested();
        }
        const unsigned total=rankedTime();
        if (!run.assisted && total && (!bestTime || total<bestTime)) {
            unsigned record[]={0x31525342,total,0};
            record[2]=fingerprint(reinterpret_cast<const unsigned char *>(record),8);
            if (writeFile(bestFile,record,sizeof(record))) {
                bestTime=total;
                run.record=true;
            }
        }
        if (!run.assisted) achievements_boss_rush_clear(total,total!=0 && !run.hurt);
        run.results=true;
    } else if (run.phase==Phase::defeated) run.results=true;
    run.phase=Phase::idle;
    active=-1; replay=armed=false;
    return 0;
}
extern "C" int boss_rush_take_results() {
    const bool pending=rush::run.results;
    rush::run.results=false;
    return pending;
}
extern "C" const char *boss_rush_title() {
    return rush::run.index==rush::count ? "Boss Rush Complete" : "Boss Rush Failed";
}
extern "C" void boss_rush_caption(unsigned line,char *text,size_t length) {
    using namespace rush;
    if (!length) return;
    text[0]=0;
    auto timed=[&](const char *label,unsigned t) {
        if (t) snprintf(text,length,"%s   %02u:%02u.%02u",label,t/6000,t/100%60,t%100);
        else snprintf(text,length,"%s   --:--.--",label);
    };
    if (run.index<count) {
        if (line==1) snprintf(text,length,"Fell to %s",names[run.index]);
        if (line==2) snprintf(text,length,"Bosses defeated   %u of %u",run.index,count);
        if (line==4) snprintf(text,length,"Try again from the beginning.");
    } else if (line<count) {
        timed(names[line],run.split[line]-(line ? run.split[line-1] : 0));
    } else if (line==count) {
        timed(run.assisted ? "Assisted time" : "Total time",rankedTime());
    } else if (line==4) {
        if (run.record) snprintf(text,length,"New personal best!");
        else if (bestTime) timed("Personal best",bestTime);
    }
}

extern "C" int story_plus_available() { return plus::unlocked; }
extern "C" unsigned story_equipment_slot(unsigned id) {
    return plus::run.playing && plus::weapon(id) ? plus::best(id) : id;
}
static void prefixNewGamePlus(char *name,size_t limit) {
    if (!name || !strncmp(name,"NG+ ",4)) return;
    size_t n=strlen(name);
    if (n>limit) return;
    memmove(name+4,name,n+1);
    memcpy(name,"NG+ ",4);
}
extern "C" void story_label_save(char *name) {
    // Native save names have a 60-byte display limit including the date.
    if (plus::run.playing) prefixNewGamePlus(name,27);
}
extern "C" void story_label_slot(char *caption,const char *savedName) {
    // Native load/save lists rebuild the localized caption from the chapter ID.
    // Restore the marker from this slot, independent of the running campaign.
    if (savedName && !strncmp(savedName,"NG+ ",4)) prefixNewGamePlus(caption,55);
}
extern "C" void story_loadout_caption(char *text,size_t length) {
    unsigned weapons=0,spells=0;
    for (unsigned id:plus::weapons)
        if ((plus::cleared.gear&plus::bit(id)) && plus::best(id,&plus::cleared)==id) ++weapons;
    for (unsigned i=0;i<12;++i) if (plus::cleared.spells&plus::bit(i)) ++spells;
    snprintf(text,length,"%u weapon%s    %u spell%s",weapons,weapons==1?"":"s",spells,spells==1?"":"s");
}
extern "C" int story_request_plus() {
    if (!plus::unlocked || ram<unsigned>(0x163d21c)) return 0;
    requested=-1; requestedRecovery=museumRequested=false;
    staged.clear(); replayKit=nullptr;
    plus::requested=true;
    return 1;
}
extern "C" int story_campaign_finished() {
    if (boss_rush_active() || museumActive || (ram<unsigned>(0x165a08c)&1) || (active!=8 && currentChapter()!=8)) return 0;
    if (replay && plus::unlocked) return 0;
    const bool crowned=plus::run.playing && !replay;
    auto kit=plus::snapshot();
    if (kit.gear) plus::remember(kit);
    return crowned;
}
extern "C" void story_seed_plus() {
    if (plus::run.playing) {
        // Boss maps and old saves can force a base model into an equipped slot.
        plus::normalize();
        return;
    }
    if (!plus::pending || currentChapter()!=0 || museumActive || replay || ram<unsigned>(0x163c6d8)) return;
    plus::pending=false;
    plus::run={true,plus::bit(15),0};
    plus::apply(plus::cleared);
}
extern "C" void story_pack_plus(void *packet,unsigned size) {
    if (size<0x430 || size>STORY_SAVE_CAPACITY) return;
    auto *p=static_cast<unsigned char *>(packet);
    size_t spells=spellOffset(p,size);
    if (!spells || spells+0x40>size) return;
    const bool playing=plus::run.playing && !museumActive && !(ram<unsigned>(0x165a08c)&1);
    unsigned state=playing ? plus::header|plus::run.learned : 0;
    unsigned gear=playing ? plus::gearTag|plus::run.found : 0;
    memcpy(p+0x1c,&state,4);
    memcpy(p+spells+0x3c,&gear,4);
}
extern "C" void story_unpack_plus(const void *packet) {
    // Runs after the game's checksum check, before either restore branch.
    unsigned size=validPacket(packet,STORY_SAVE_CAPACITY);
    plus::run=plus::readProgress(packet,size);
    if (plus::run.playing) plus::pending=false;
}
extern "C" unsigned story_book_available(unsigned found) {
    if (!found && (plus::run.playing || boss_rush_active() || survival_active())) {
        // Only input and HUD consult this. Quest item 331 remains in the world.
        for (unsigned i=0;i<12;++i) if (plus::learned(i)==1) return 1;
    }
    return found;
}
extern "C" unsigned story_quest_item(unsigned raw) {
    if (!plus::run.playing) return raw;
    unsigned id=uint16_t(raw);
    if (plus::weapon(id)) {
        if (!(plus::run.found&plus::bit(id))) return 0xffff;
        return plus::best(id);
    }
    if (id>=200 && id<212 && !(plus::run.learned&plus::bit(id-200))) return 0xffff;
    return raw;
}
extern "C" int story_duplicate_weapon(unsigned id,unsigned quantity) {
    if (!plus::run.playing || !plus::weapon(id)) return 0;
    plus::run.found|=plus::bit(id);
    const unsigned equipped=plus::best(id);
    if (plus::owned(equipped)!=1) return 0;
    // The caller still consumes the world pickup and completes its event.
    // Keep the higher tier and only add the pickup's normal ammunition.
    unsigned a=plus::ammoType(equipped);
    if (a && quantity && quantity<0x8000) {
        plus::reserve(a)=int16_t(plus::amount(plus::reserve(a)+int(quantity)));
        ram<unsigned>(0x163600+16*a)=1;
    }
    return 1;
}
extern "C" void story_weapon_upgraded(unsigned id) {
    if (!plus::run.playing || !plus::weapon(id)) return;
    plus::run.found|=plus::bit(id);
    plus::normalize();
}
extern "C" void story_weapon_removed(unsigned id) {
    if (plus::run.playing && plus::weapon(id)) plus::run.found&=~plus::bit(id);
}
extern "C" int story_duplicate_spell(unsigned id) {
    if (!plus::run.playing || id>=12) return 0;
    plus::run.learned|=plus::bit(id);
    return plus::learned(id)==1;
}

extern "C" void story_init(const wchar_t *profile) {
    recovery.clear(); legacyKits={}; reached=1;
    folder=std::wstring(profile)+L"\\Story";
    CreateDirectoryW(folder.c_str(),nullptr);
    folder+=L"\\";
    rush::reset();
    Bytes data;
    if (readFile(folder+L"chapters.dat",data) && data.size()==4) {
        unsigned saved=word(data.data(),0);
        if (saved && saved<=chapterCount) reached=saved;
    }
    const auto clears=achievements::unlocked();
    unsigned known=reached;
    Bytes ending;
    for (unsigned i=0;i<chapterCount;++i) if (clears[i]) known=std::max(known,std::min(chapterCount,i+2));
    vessels::History history;
    std::wstring slots=std::wstring(profile)+L"\\UDATA\\5451000b\\";
    WIN32_FIND_DATAW item{};
    HANDLE cursor=FindFirstFileW((slots+L"*").c_str(),&item);
    if (cursor!=INVALID_HANDLE_VALUE) {
        do {
            if (!(item.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || item.cFileName[0]==L'.') continue;
            const std::wstring path=slots+item.cFileName+L"\\SAVEDGAME.DAT";
            if (!readFile(path,data) || !validPacket(data.data(),data.size())) continue;
            history.inspect(data);
            if (plus::tagged(data)) continue;
            auto sequence=word(data.data(),8);
            if (sequence==11 && spellOffset(data.data(),word(data.data(),0))) ending=data;
            int index=indexOf(sequence);
            if (index>=0) {
                WIN32_FILE_ATTRIBUTE_DATA attrs{};
                GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&attrs);
                const ULONGLONG modified=(ULONGLONG(attrs.ftLastWriteTime.dwHighDateTime)<<32)|attrs.ftLastWriteTime.dwLowDateTime;
                if (modified>=legacyKits[index].modified) legacyKits[index]={data,modified};
                if (!(word(data.data(),12)&1) && GetFileAttributesW((folder+entryName(index)).c_str())==INVALID_FILE_ATTRIBUTES)
                    writeRecord(entryName(index),data.data(),word(data.data(),0));
            }
            if (sequence==5) index=4;
            if (sequence==11) index=8;
            if (index>=0) known=std::max(known,unsigned(index+1));
        } while (FindNextFileW(cursor,&item));
        FindClose(cursor);
    }
    if (readRecord(L"checkpoint.dat",recovery,true))
        known=std::max(known,unsigned(indexOf(word(recovery.data(),8))+1));
    plus::initialize(clears,ending);
    history.inspect(recovery);
    history.inspect(plus::checkpoint);
    learn(known);
    vessels::load(history);
}
extern "C" void story_vessel_collected(unsigned item) {
    if (active<0 || active!=currentChapter() || museumActive || boss_rush_active() || survival_active()) return;
    const unsigned bit=vessels::flag(item,vessels::mask(active));
    if (!bit || (vessels::found&bit)) return;
    vessels::found|=bit;
    vessels::unknown&=~bit;
    vessels::store();
}
extern "C" void story_chapter_progress(unsigned index,StoryChapterProgress *progress) {
    using namespace vessels;
    *progress={};
    if (index>=reached) return;
    const unsigned pair=mask(index);
    const unsigned count=unsigned(std::bitset<8>(found).count());
    if (!pair || (unknown&pair)) {
        snprintf(progress->total,sizeof(progress->total),"Vessels recorded   %u of 8",count);
    } else {
        snprintf(progress->chapter,sizeof(progress->chapter),"Chapter   %u percent",
                 unsigned(std::bitset<8>(found&pair).count())*50);
        snprintf(progress->total,sizeof(progress->total),"Total   %u of 8",count);
    }
    if (!pair) return;
    // Without a record, show where to look without claiming a miss.
    auto status=[&](unsigned item) {
        const unsigned bit=flag(item,pair);
        return found&bit ? "   Found" : unknown&bit ? "" : "   Missing";
    };
    snprintf(progress->health,sizeof(progress->health),"Health vessel%s",status(health));
    snprintf(progress->mana,sizeof(progress->mana),"Mana vessel%s",status(mana));
    progress->healthLocation=chapters[index].healthLocation;
    progress->manaLocation=chapters[index].manaLocation;
}
extern "C" unsigned story_chapter_count() { return reached; }
extern "C" const char *story_chapter_name(unsigned index) { return index<reached ? chapters[index].name : ""; }
extern "C" unsigned story_recovery_count() {
    return unsigned(!recovery.empty())+unsigned(!plus::checkpoint.empty());
}
static const Bytes &recoveryAt(unsigned index) {
    return index==0 && !recovery.empty() ? recovery : plus::checkpoint;
}
extern "C" const char *story_recovery_name(unsigned index) {
    if (index>=story_recovery_count()) return nullptr;
    return chapters[indexOf(word(recoveryAt(index).data(),8))].name;
}
extern "C" const char *story_recovery_label(unsigned index) {
    if (index>=story_recovery_count()) return "Load Saved Game";
    return &recoveryAt(index)==&recovery ? "Resume Checkpoint" : "Resume New Game+";
}
extern "C" int story_museum_available() {
    // A first-level-only installation lacks the museum map and its exhibits.
    const wchar_t *files[] = {L"game/Maps/BINXMF/EDMap3.BIN", L"game/Maps/BINXMF/EDMap3.XMF",
                              L"game/Maps/NAI/EDMap3.nai", L"media/museum/gallery.bin"};
    for (const auto *path : files) {
        WIN32_FILE_ATTRIBUTE_DATA file{};
        if (!GetFileAttributesExW(path,GetFileExInfoStandard,&file) ||
            (file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !(file.nFileSizeLow || file.nFileSizeHigh))
            return 0;
    }
    return 1;
}
extern "C" int story_request_museum() {
    if (ram<unsigned>(0x163d21c) || !story_museum_available()) return 0;
    staged.clear();
    entryLoadout.clear();
    replayKit=nullptr;
    requested=indexOf(3); // The tour borrows the museum map even on a new profile.
    requestedRecovery=false;
    museumRequested=true;
    return 1;
}
extern "C" int story_museum_active() { return museumActive.load(); }
extern "C" int story_request_chapter(unsigned index) {
    if (index>=reached) return 0;
    staged.clear();
    entryLoadout.clear();
    replayKit=nullptr;
    if (index && readRecord(entryName(index),entryLoadout,false) && !plus::tagged(entryLoadout) && word(entryLoadout.data(),8)==chapters[index].sequence)
        replayKit=&entryLoadout;
    if (index && !replayKit) {
        for (int i=int(index);i>=0;--i) {
            if (!legacyKits[i].packet.empty()) { replayKit=&legacyKits[i].packet; break; }
        }
    }
    requested=int(index);
    requestedRecovery=false;
    return 1;
}
extern "C" int story_request_recovery(unsigned index) {
    if (index>=story_recovery_count()) return 0;
    replayKit=nullptr;
    staged=recoveryAt(index);
    requested=indexOf(word(staged.data(),8));
    requestedRecovery=true;
    return requested>=0;
}
extern "C" int story_begin_requested() {
    plus::run={};
    plus::pending=plus::requested && requested<0;
    plus::requested=false;
    museumActive=museumRequested;
    museumRequested=false;
    active=-1; armed=false; replay=false; replayCheckpoint.clear(); noticeUntil=0;
    if (requested<0) return 0;
    const Chapter &chapter=chapters[requested];
    if (rush::run.phase==rush::Phase::queued && requested==rush::route[rush::run.index])
        rush::run.phase=rush::Phase::fighting;
    else rush::run={};
    replay=!requestedRecovery && !boss_rush_active();
    armed=requestedRecovery;
    bool restore=!staged.empty();
    if (restore) installPacket(staged);
    ram<unsigned>(0x160f64)=chapter.sequence;
    ram<unsigned>(0x163c6dc)=chapter.map;
    ram<unsigned>(0x1634bf8)=(ram<unsigned>(0x1634bf8)&~0x4020u)|0x80u|(restore ? 0x4000u : 0);
    ram<unsigned>(0x163c6d8)=restore;
    ram<unsigned>(0x1628148)=restore ? 1 : 0;
    ram<unsigned>(0x160f60)=restore ? 0 : 1;
    ram<unsigned>(0x16015c)=8;
    ram<unsigned>(0x16d930)=0;
    ram<unsigned>(0x161a78)=1;
    ram<unsigned>(0x16d59c)=0;
    requested=-1;
    staged.clear();
    return 1;
}
extern "C" int story_remember_entry(void *save) {
    if (museumActive || boss_rush_active() || plus::run.playing) return 0;
    int index=currentChapter();
    if (index<0 || ram<unsigned>(0x163c6d8) || (word(save,12)&1) || word(save,8)!=chapters[index].sequence) return 0;
    unsigned size=validPacket(save,STORY_SAVE_CAPACITY);
    if (!size) return 0;
    if (!replay) { writeRecord(entryName(index),save,size); return 0; }
    if (!replayKit) return 0;
    // Replay grants the weapons and spells already learned at this point.
    // Leave the new chapter's health, ammo, tokens, quests and position intact.
    const auto &old=*replayKit;
    const size_t srcSpells=spellOffset(old.data(),word(old.data(),0)), dstSpells=spellOffset(save,size);
    auto *fresh=static_cast<unsigned char *>(save);
    auto grant=[&](size_t from,size_t to,unsigned count) {
        for (unsigned i=0;i<count;++i) {
            if (!word(fresh,to+4*i)) memcpy(fresh+to+4*i,old.data()+from+4*i,4);
        }
    };
    grant(0x22c,0x22c,37);
    if (srcSpells && dstSpells) grant(srcSpells+8,dstSpells+8,13);
    int check=packetChecksum(save,size);
    memcpy(fresh+20,&check,4);
    replayKit=nullptr;
    return 1;
}
extern "C" void story_world_restored() {
    achievements_save_loaded();
    // Both a full level load and an in-place death retry restore the actor
    // table here. No chapter starts, museum tours or active gameplay ticks.
    if (museumActive || currentChapter()<0 || possessing()) return;
    const unsigned ash=ashBody();
    if (!ash || ash!=ram<unsigned>(0x1619bdc) ||
        !(ram<unsigned>(ash+0xf4)&actorFade) || ram<int16_t>(ash+0x110)<=0) return;
    ram<unsigned>(ash+0xf4)&=~actorFade;
    ram<unsigned>(0x1651e78)=ash;
}
extern "C" void story_level_started() {
    arrivalActor=0;
    // Declining an Arcade retry leaves the results flag set through the
    // area picker. A fresh level owns its controls again, even when the
    // frontend goes straight to another mode without a pause/resume.
    ram<unsigned>(0x16379ac)=0;
    // Tours use the native level loader but never advance chapters or arm a checkpoint.
    active=(museumActive || boss_rush_active()) ? -1 : currentChapter();
    if (rush::run.phase==rush::Phase::fighting && !rush::run.placed) rush::loadout();
    if (active<0) { plus::run={}; plus::pending=false; }
    story_seed_plus();
    if (active>=0) learn(unsigned(active+1));
    const auto &packet=retryPacket();
    if (packet.empty() || active!=indexOf(word(packet.data(),8))) { armed=false; replayCheckpoint.clear(); }
    savedTier=-1; eligibleSince=0; retryAfter=0;
}
extern "C" int story_checkpoint_due() {
    if (active<0 || currentChapter()!=active || ram<unsigned>(0x16d5d0)!=1) return 0;
    const unsigned actor=ram<unsigned>(0x1619bdc);
    if (ram<unsigned>(0x1609e20) || ram<unsigned>(0x163d21c) || ram<unsigned>(0x16379ac) ||
        ram<unsigned>(0x165a040) || ram<unsigned>(0x1628158) || !actor || actor!=ashBody() ||
        actor!=ram<unsigned>(0x1651e78) || possessing() || (ram<unsigned>(actor+0xf4)&actorFade) ||
        ram<int16_t>(actor+0x110)<=0) { eligibleSince=0; return 0; }
    int tier=journalTier();
    if (savedTier<0) savedTier=tier;
    if (tier<=savedTier) { eligibleSince=0; return 0; }
    ULONGLONG now=GetTickCount64();
    if (!eligibleSince) eligibleSince=now;
    return now-eligibleSince>=1500 && now>=retryAfter;
}
extern "C" void story_store_checkpoint(const void *save) {
    const unsigned size=validPacket(save,STORY_SAVE_CAPACITY);
    if (boss_rush_active() || !size || (word(save,12)&1)==0 || indexOf(word(save,8))!=active ||
        plus::readProgress(save,size).playing!=plus::run.playing ||
        (!replay && !writeRecord(plus::run.playing ? L"plus-checkpoint.dat" : L"checkpoint.dat",save,size))) {
        retryAfter=GetTickCount64()+30000;
        return;
    }
    const auto *p=static_cast<const unsigned char *>(save);
    retryPacket().assign(p,p+size);
    armed=true; savedTier=journalTier(); eligibleSince=0;
    replayNotice=replay;
    noticeUntil=GetTickCount64()+3000;
}
extern "C" void story_manual_saved() { armed=false; }
extern "C" int story_can_retry() {
    const auto &packet=retryPacket();
    return armed && !packet.empty() && currentChapter()==indexOf(word(packet.data(),8));
}
extern "C" void story_prepare_retry() { installPacket(retryPacket()); }
extern "C" int story_cutscene_input(unsigned held, int button_pressed) {
    static bool previous=false;
    static unsigned drain=0;
    drain &= held;
    const unsigned state=ram<unsigned>(0x1609e20);
    const bool campaign=currentChapter()>=0 && ram<unsigned>(0x16d5d0)==1;
    const bool scene=state>=1 && state<=4 && campaign && !ram<unsigned>(0x163d21c);
    const bool paused=ram<unsigned>(0x163d21c)!=0;
    if (!state) arrivalActor=0;
    if (scene && !museumActive && ram<uint8_t>(0x1609f83)==6) {
        const unsigned ash=ashBody();
        if (ash && ash==ram<unsigned>(0x1619bdc) && (ram<unsigned>(ash+0xf4)&actorFade) && !possessing())
            arrivalActor=ash;
    }
    dialogue_audio_tick((scene || (paused && state>=1 && state<=4 && currentChapter()>=0)) &&
                        !museumActive && !fadeOutAt.load() && !skipping.load(),paused,campaign && !museumActive);
    const ULONGLONG now=sceneTimeMs();
    ULONGLONG out=fadeOutAt.load(), in=fadeInAt.load();
    if (!scene) {
        skipHint={}; skipping=false;
        if (out && !in) {
            // If the scene finished during fade-out, reverse at its current brightness.
            const auto elapsed=std::min(fadeOutMs,now-out);
            fadeInAt=in=now-(fadeOutMs-elapsed)*fadeInMs/fadeOutMs;
        }
    } else {
        // The Extras tour only needs the map initialization and final camera
        // handoff. Drain the script immediately, with no visible first shot.
        if (museumActive && !out) fadeOutAt=out=now-fadeOutMs;
        skipHint.scene=!museumActive;
        // Ignore a combat button already down as the scene begins. Each
        // button arms independently and earns its own uninterrupted hold.
        if (!previous) skipHint.blocked=held;
        skipHint.blocked &= held;
        if (!out) {
            if (previous && button_pressed) skipHint.reveal(now);
            const unsigned eligible=held & ~skipHint.blocked;
            if (!(eligible & skipHint.button)) {
                skipHint.button=(eligible & STORY_INPUT_CONSUME_ACCEPT) ? STORY_INPUT_CONSUME_ACCEPT : eligible;
                skipHint.holdAt=skipHint.button ? now : 0;
                if (skipHint.button) skipHint.reveal(now);
            }
            if (skipHint.button && now-skipHint.holdAt>=skipHoldMs) {
                fadeOutAt=out=now;
                skipHint.completed=true;
                skipHint.visibleUntil=now;
            }
        }
        skipping=out && !in && now>=out+fadeOutMs;
        drain |= held;
    }
    if (in && now>=in+fadeInMs) { fadeOutAt=0; fadeInAt=0; }
    static unsigned lastGain=256;
    unsigned gain=story_scene_brightness();
    if (gain!=lastGain) { game_audio_scene_gain(gain); lastGain=gain; }
    previous=scene;
    if (fadeOutAt.load()) {
        drain |= held;
        return STORY_INPUT_TRANSITION;
    }
    return int(drain);
}
extern "C" unsigned story_scene_brightness() {
    if (museumActive && ram<unsigned>(0x160f64)==3 && ram<unsigned>(0x16d5d0)==1 &&
        !ram<unsigned>(0x163d21c)) {
        const unsigned state=ram<unsigned>(0x1609e20);
        if (state>=1 && state<=4) return 0;
    }
    const ULONGLONG out=fadeOutAt.load(), in=fadeInAt.load();
    if (!out) return 256;
    const ULONGLONG now=sceneTimeMs();
    const ULONGLONG at=in ? in : out, duration=in ? fadeInMs : fadeOutMs;
    const float t=float(std::min(duration,now>at ? now-at : 0ull))/float(duration);
    const unsigned eased=unsigned(256.f*t*t*(3.f-2.f*t)+.5f);
    return in ? eased : 256-eased;
}
extern "C" int story_skipping() { return skipping.load(); }
extern "C" void story_skip_finished() {
    // The handoff can open a timed mission notice that suspends the world loop.
    // Reveal it as soon as the native sequencer releases the camera.
    if (!skipping.exchange(false)) return;
    const unsigned ash=arrivalActor.exchange(0);
    if (ash && !museumActive && currentChapter()>=0 && !ram<unsigned>(0x1609e20) &&
        ash==ashBody() && ash==ram<unsigned>(0x1619bdc) && ash==ram<unsigned>(0x1651e78) &&
        !possessing() && ram<int16_t>(ash+0x110)>0)
        ram<unsigned>(ash+0xf4)&=~actorFade;
    fadeInAt=sceneTimeMs();
}
extern "C" StoryHudNotice story_hud_notice() {
    if (skipHint.scene) {
        const ULONGLONG now=sceneTimeMs();
        const unsigned opacity=unsigned(256.f*skipHint.opacity(now)+.5f);
        if (opacity) {
            int fill=0;
            if (skipHint.completed) fill=256;
            else if (skipHint.button && now>=skipHint.holdAt)
                fill=int(256*std::min(skipHoldMs,now-skipHint.holdAt)/skipHoldMs);
            return {nullptr,opacity,fill,skipHint.button};
        }
    } else if (noticeUntil.load()>GetTickCount64()) {
        return {replayNotice.load() ? L"Replay checkpoint" : L"Checkpoint saved",256,-1,0};
    }
    return {nullptr,0,-1,0};
}

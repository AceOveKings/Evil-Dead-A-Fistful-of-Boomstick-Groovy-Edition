// Exercise the same entry, pickup and save callbacks used by the translated game.
// The fake guest RAM and private temporary profile keep these tests independent of UDATA.
#include "story_progress.h"
#include "boss_rush.h"
#include "achievements.h"
#include "platform/host_time.h"
#include <windows.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fs=std::filesystem;
static std::array<unsigned char,0x1680000> guest{};
template<class T=unsigned> T &mem(unsigned address) {
    return *reinterpret_cast<T *>(guest.data()+address);
}
extern "C" ptrdiff_t xbox_GetMemoryOffset() { return reinterpret_cast<ptrdiff_t>(guest.data()); }
static uint64_t clockMs=1000;
extern "C" uint64_t xbox_HostNowNs() { return clockMs*1000000; }
void game_audio_scene_gain(unsigned) {}
static unsigned rushAwards, lastTime;
static int clean, survival;
extern "C" int survival_active() { return survival; }
extern "C" void achievements_save_loaded() {}
extern "C" void achievements_boss_rush_clear(unsigned duration,int unscathed) {
    ++rushAwards; lastTime=duration; clean=unscathed;
}
void dialogue_audio_tick(bool,bool,bool) {}
static std::bitset<achievements::count> awards;
namespace achievements { std::bitset<count> unlocked() { return awards; } }
#define REQUIRE(test) do { if (!(test)) { std::fprintf(stderr,"Failed line %d - %s\n",__LINE__,#test); std::exit(1); } } while (0)
using Packet=std::array<unsigned char,0x800>;
static void writeWord(Packet &p,unsigned off,unsigned value) { memcpy(p.data()+off,&value,4); }
static void checksum(Packet &p) {
    writeWord(p,20,0);
    int sum=0;
    for (auto byte:p) sum^=static_cast<signed char>(byte);
    writeWord(p,20,sum);
}
static Packet packet(unsigned sequence,bool world) {
    Packet p{};
    writeWord(p,0,unsigned(p.size())); writeWord(p,4,0x023c03f7);
    writeWord(p,8,sequence); writeWord(p,12,world); writeWord(p,24,123);
    // Zero actors and zero mission threads put the spell table at 0x5b0.
    story_pack_plus(p.data(),unsigned(p.size()));
    checksum(p);
    return p;
}
static void level(unsigned sequence,unsigned map) {
    mem(0x1634bf8)=0x80; mem(0x160f64)=sequence; mem(0x163c6dc)=map;
    story_level_started();
}
static unsigned &gear(unsigned id) { return mem(0x1603dc0+4*id); }
static unsigned &spell(unsigned id) { return mem(0x16041e4+4*id); }
static auto contents(const fs::path &name) {
    std::ifstream f(name,std::ios::binary);
    return std::vector<char>(std::istreambuf_iterator<char>(f),{});
}
static void testRush(const fs::path &root) {
    const auto story=root/"Story";
    auto original=contents(story/"new-game-plus.dat");
    auto checkpoint=contents(story/"checkpoint.dat");
    const unsigned reached=story_chapter_count();
    const auto record=story/"boss-rush.dat";
    REQUIRE(!boss_rush_active() && boss_rush_damage(20)==20 && !boss_rush_clear(4));
    unsigned pickups=99;
    REQUIRE(!boss_rush_pickups(&pickups) && !pickups);
    mem<uint16_t>(0x1620e20)=5;
    REQUIRE(boss_rush_drop_count(26)==5);
    constexpr unsigned actor=0x3100;
    auto checkPickups=[&](){
        const auto *list=boss_rush_pickups(&pickups);
        REQUIRE(list && pickups==4);
        unsigned heals=0;
        for (unsigned k=0;k<pickups;++k) {
            REQUIRE(list[k].quantity && list[k].x>0 && list[k].z>0);
            if (list[k].item==370) ++heals;
            else REQUIRE(list[k].item>100 && list[k].item<118);
        }
        REQUIRE(heals==2 && !boss_rush_pickups(&pickups) && !pickups);
        // The five-slot limit on Trisha's own pickups ignores other supplies.
        constexpr unsigned first=0x1620e24, stride=0x104;
        for (unsigned k=0;k<4;++k) {
            mem(first+k*stride)=2;
            mem<uint16_t>(first+k*stride+0xec)=uint16_t(list[k].item);
        }
        mem(first+4*stride)=2;
        mem<uint16_t>(first+4*stride+0xec)=26;
        mem<uint16_t>(0x1620e20)=5;
        REQUIRE(boss_rush_drop_count(26)==1);
        mem(first+4*stride)=0;
        REQUIRE(boss_rush_drop_count(26)==0);
    };
    auto start=[&](){
        REQUIRE(boss_rush_request() && !boss_rush_request());
        REQUIRE(!boss_rush_leave() && story_begin_requested());
        REQUIRE(mem(0x160f64)==4 && mem(0x163c6dc)==10);
        mem(0x1619bdc)=actor;
        mem<int16_t>(actor+0x110)=800;
        mem(0x163614)=0;
        story_level_started();
        checkPickups();
        mem(0x16d5d0)=1;
        REQUIRE(boss_rush_active() && !story_can_retry());
        REQUIRE(gear(4) && gear(15) && spell(11) && story_book_available(0));
        REQUIRE(mem<int16_t>(0x163614)+mem<int16_t>(0x163616)==48);
        REQUIRE(!story_checkpoint_due() && !story_campaign_finished());
        auto entry=packet(4,false);
        REQUIRE(!story_remember_entry(entry.data()));
        auto save=packet(4,true);
        story_store_checkpoint(save.data());
    };
    start();
    REQUIRE(boss_rush_damage(-3)==-3 && boss_rush_damage(0)==0 && boss_rush_damage(20)==30);
    REQUIRE(boss_rush_damage(32767)==32767);
    REQUIRE(boss_rush_clear(7)); // Wrong arena, never advance to another chapter.
    mem(0x16d930)=1;
    REQUIRE(!boss_rush_leave() && !mem(0x16d930) && !boss_rush_take_results());
    start();
    boss_rush_defeat(); mem(0x16d930)=1;
    REQUIRE(!boss_rush_leave() && boss_rush_take_results() && !boss_rush_take_results());
    char line[48]{};
    boss_rush_caption(1,line,sizeof(line));
    REQUIRE(strstr(line,"Payne") && !strchr(line,':'));
    REQUIRE(!fs::exists(record) && !rushAwards && !boss_rush_active());
    start();
    REQUIRE(!boss_rush_leave() && !boss_rush_take_results()); // Pause / Quit
    auto finish=[&](int ticks,bool injury,bool assisted) {
        mem(0x16379ac)=1; // leave a completed Arcade round via No on Retry
        start();
        REQUIRE(mem(0x16379ac)==0);
        const unsigned seq[]={4,8,10}, stage[]={4,7,9};
        for (unsigned i=0;i<3;++i) {
            REQUIRE(mem(0x160f64)==seq[i] && mem(0x163c6dc)==10+i && !mem(0x16d930));
            if (i) {
                // Deliberately clobber the guest slots as the level loader does.
                mem(0x1619bdc)=actor+i*0x400;
                mem<int16_t>(mem(0x1619bdc)+0x110)=800;
                gear(15)=spell(11)=0;
                mem(0x163614)=0x00020030;
                mem(0x163644)=0;
                mem<float>(0x16041c0)=100;
                mem<uint8_t>(0x1628d81)=0;
                story_level_started();
                checkPickups();
                REQUIRE(mem<int16_t>(mem(0x1619bdc)+0x110)==(injury ? 725 : 800));
                REQUIRE(gear(15) && spell(11));
                REQUIRE(mem(0x163614)==(i==1 ? 0 : 8)); // no free reload
                REQUIRE(mem<int16_t>(0x163644)==7 && mem<int16_t>(0x163646)==1);
                REQUIRE(mem<float>(0x16041c0)==(i==1 ? 37.5f : 0.f));
                REQUIRE(mem<uint8_t>(0x1628d81)==1);
            }
            REQUIRE(!story_campaign_finished());
            mem(0x1609e20)=1; boss_rush_tick(1,1,0,800); mem(0x1609e20)=0;
            mem(0x163d21c)=1; boss_rush_tick(1,1,0,800); mem(0x163d21c)=0;
            boss_rush_tick(1,0,0,800);
            const bool timed=ticks>=0 || i!=1;
            for (int j=0;j<std::abs(ticks);++j) boss_rush_tick(.5f,timed,assisted && i==1,800);
            if (injury && !i) {
                REQUIRE(boss_rush_damage(50)==75);
                mem<int16_t>(actor+0x110)=725;
            }
            mem(0x163614)=i ? 8 : 0; // collected eight shells in fight two
            mem<int16_t>(0x163644)=7; mem<int16_t>(0x163646)=1;
            mem<float>(0x16041c0)=i ? 0.f : 37.5f;
            mem<uint8_t>(0x1628d81)=1;
            REQUIRE(boss_rush_clear(stage[i]) && boss_rush_clear(stage[i]));
            mem(0x16d930)=1;
            REQUIRE(boss_rush_leave()==(i<2));
        }
        REQUIRE(!boss_rush_active() && boss_rush_take_results());
        REQUIRE(!strcmp(boss_rush_title(),"Boss Rush Complete"));
    };
    finish(60,true,false);
    REQUIRE(rushAwards==1 && !clean && lastTime==300);
    boss_rush_caption(3,line,sizeof(line));
    REQUIRE(strstr(line,"00:03.00"));
    auto best=contents(record);
    REQUIRE(!best.empty());
    finish(120,false,false);
    REQUIRE(rushAwards==2 && clean && lastTime==600 && contents(record)==best);
    finish(30,false,true);
    REQUIRE(rushAwards==2 && contents(record)==best);
    finish(0,false,false);
    REQUIRE(rushAwards==3 && !lastTime && !clean && contents(record)==best);
    boss_rush_caption(0,line,sizeof(line));
    REQUIRE(strstr(line,"--:--.--"));
    finish(-30,false,false); // a single missed split also disqualifies a time
    REQUIRE(rushAwards==4 && !lastTime && contents(record)==best);
    boss_rush_caption(3,line,sizeof(line));
    REQUIRE(strstr(line,"--:--.--"));
    REQUIRE(story_chapter_count()==reached && contents(story/"checkpoint.dat")==checkpoint);
    REQUIRE(contents(story/"new-game-plus.dat")==original && !fs::exists(story/"chapter-4.entry"));
    REQUIRE(boss_rush_damage(20)==20 && !boss_rush_clear(9));
    guest.fill(0); story_init(root.c_str());
    finish(120,false,false);
    boss_rush_caption(4,line,sizeof(line));
    REQUIRE(strstr(line,"00:03.00"));
    REQUIRE(fs::remove(record));
    guest.fill(0); story_init(root.c_str());
}
static void testSkip() {
    constexpr unsigned accept=STORY_INPUT_CONSUME_ACCEPT,start=STORY_INPUT_CONSUME_START;
    mem(0x16d5d0)=1;
    auto tick=[](unsigned elapsed,unsigned held) {
        clockMs+=elapsed;
        return story_cutscene_input(held,held!=0);
    };
    for (unsigned choice : {accept,start}) {
        const unsigned other=choice==accept ? start : accept;
        mem(0x1609e20)=1;
        REQUIRE(tick(1,choice)==choice);
        REQUIRE(tick(600,choice)==choice); // A combat hold cannot skip a new scene.
        REQUIRE(!story_skipping() && !story_hud_notice().button);
        REQUIRE(!tick(1,0));
        REQUIRE(tick(1,choice)==choice);
        REQUIRE(tick(225,choice)==choice);
        auto notice=story_hud_notice();
        REQUIRE(notice.progress==128 && notice.button==choice && notice.opacity==256);
        REQUIRE(!tick(1,0));
        REQUIRE(!story_hud_notice().progress && !story_hud_notice().button);
        REQUIRE(tick(1,other)==other);
        REQUIRE(tick(385,other|choice)==(other|choice));
        REQUIRE(tick(1,choice)==choice);
        REQUIRE(story_hud_notice().button==choice && !story_hud_notice().progress);
        REQUIRE(tick(449,choice)==choice && !story_skipping());
        REQUIRE(tick(1,choice)==STORY_INPUT_TRANSITION);
        REQUIRE(story_hud_notice().progress==256);
        REQUIRE(tick(140,choice)==STORY_INPUT_TRANSITION && story_skipping());
        mem(0x1609e20)=0;
        story_skip_finished();
        REQUIRE(tick(190,choice)==choice); // Consume it through the handoff.
        REQUIRE(!tick(1,0) && !tick(1,choice));
        REQUIRE(story_hud_notice().progress==-1);
    }
    mem(0x16d5d0)=0;
}
static void testVessels(const fs::path &root) {
    REQUIRE(fs::create_directory(root));
    const auto story=root/"Story", record=story/"vessels.dat";
    story_init(root.c_str());
    StoryChapterProgress progress{};
    auto check=[&](unsigned index,const char *first,const char *second) {
        story_chapter_progress(index,&progress);
        REQUIRE(strstr(progress.health,first) || strstr(progress.mana,first));
        REQUIRE(strstr(progress.chapter,second) || strstr(progress.total,second));
        REQUIRE(!strstr(progress.chapter,"Total") && !strstr(progress.total,"percent"));
        REQUIRE(progress.healthLocation && progress.manaLocation);
        REQUIRE(strlen(progress.healthLocation)<36 && strlen(progress.manaLocation)<36);
    };
    auto noVessels=[&](unsigned index,const char *total) {
        story_chapter_progress(index,&progress);
        REQUIRE(!progress.healthLocation && !progress.manaLocation && !progress.health[0] && !progress.mana[0]);
        REQUIRE(!progress.chapter[0] && strstr(progress.total,total));
    };
    mem(0x16379ac)=1;
    level(2,1);
    REQUIRE(!mem(0x16379ac));
    noVessels(0,"0 of 8");
    check(1,"Missing","0 percent");
    REQUIRE(strstr(progress.healthLocation,"police") && strstr(progress.manaLocation,"TV station"));
    story_chapter_progress(2,&progress);
    REQUIRE(!progress.chapter[0] && !progress.total[0] && !progress.healthLocation && !progress.manaLocation);
    story_vessel_collected(370); // ordinary first aid
    survival=1;
    story_vessel_collected(302);
    survival=0;
    mem(0x165a08c)=1;
    story_vessel_collected(372);
    mem(0x165a08c)=0;
    check(1,"Missing","0 of 8");
    story_vessel_collected(302);
    auto once=contents(record);
    story_vessel_collected(302);
    REQUIRE(once==contents(record));
    check(1,"Health vessel   Found","50 percent");
    check(1,"Mana vessel   Missing","1 of 8");
    level(3,2); story_vessel_collected(372);
    level(4,10); story_vessel_collected(302);
    level(6,3); story_vessel_collected(302);
    level(7,4); story_vessel_collected(372);
    level(9,5);
    mem<float>(0x16041c4)=200.f;
    story_vessel_collected(372);
    noVessels(7,"4 of 8");
    story_init(root.c_str());
    check(1,"Health vessel   Found","4 of 8");
    check(2,"Mana vessel   Found","50 percent");
    REQUIRE(!strcmp(progress.chapter,"Chapter   50 percent") && !strcmp(progress.total,"Total   4 of 8"));
    REQUIRE(strstr(progress.healthLocation,"Ground floor") && strstr(progress.manaLocation,"Upstairs"));
    noVessels(3,"4 of 8");
    check(4,"Health vessel   Found","50 percent");
    REQUIRE(strstr(progress.healthLocation,"hill") && strstr(progress.manaLocation,"barn"));
    check(5,"Mana vessel   Found","50 percent");
    REQUIRE(strstr(progress.healthLocation,"fort") && strstr(progress.manaLocation,"fort"));
    noVessels(6,"4 of 8");
    REQUIRE(story_request_chapter(1) && story_begin_requested());
    story_level_started();
    story_vessel_collected(372);
    check(1,"Mana vessel   Found","100 percent");
    check(1,"Health vessel   Found","5 of 8");
    // Legacy Downtown world. The health pickup remains. The mana vessel
    // is gone and the meter is larger. A corrupt record is never trusted.
    auto world=packet(2,true);
    writeWord(world,0x434,1);
    writeWord(world,0x448,302);
    writeWord(world,0x42c,800);
    const float capacity=120.f;
    memcpy(world.data()+0x5d4,&capacity,4);
    checksum(world);
    std::ofstream(record,std::ios::binary)<<"bad";
    const auto slots=root/"UDATA"/"5451000b"/"test";
    REQUIRE(fs::create_directories(slots));
    auto save=[&] {
        std::ofstream(slots/"SAVEDGAME.DAT",std::ios::binary).write(
            reinterpret_cast<const char *>(world.data()),world.size());
        story_init(root.c_str());
    };
    save();
    check(1,"Health vessel   Missing","50 percent");
    check(1,"Mana vessel   Found","1 of 8");
    check(2,"Health vessel","1 of 8");
    REQUIRE(!strcmp(progress.health,"Health vessel") && !strcmp(progress.mana,"Mana vessel"));
    REQUIRE(!progress.chapter[0]);
    writeWord(world,0x434,0xffffffff);
    writeWord(world,0x42c,1600);
    checksum(world);
    save();
    check(1,"Missing","1 of 8");
    REQUIRE(!story_begin_requested()); // Leave Chapter Select before the normal campaign tests.
    fs::remove_all(root);
    guest.fill(0);
}
static void testLegacyEntries(const fs::path &root) {
    REQUIRE(fs::create_directory(root));
    const auto story=root/"Story", record=story/"vessels.dat";
    story_init(root.c_str());
    auto entry=[](unsigned sequence,unsigned map,unsigned health,float mana) {
        level(sequence,map);
        auto p=packet(sequence,false);
        writeWord(p,0x42c,health);
        memcpy(p.data()+0x5b4,&mana,sizeof(mana));
        checksum(p);
        REQUIRE(!story_remember_entry(p.data()));
    };
    // The older profile reaches the temple before checklist tracking was added.
    level(4,10);
    REQUIRE(fs::remove(record));
    story_init(root.c_str());
    StoryChapterProgress p{};
    auto museum=[&] {
        story_init(root.c_str());
        story_chapter_progress(2,&p);
        REQUIRE(p.healthLocation && p.manaLocation);
    };
    auto noEvidence=[&] {
        museum();
        REQUIRE(!strcmp(p.health,"Health vessel") && !strcmp(p.mana,"Mana vessel"));
        REQUIRE(!p.chapter[0]);
    };
    entry(4,10,1200,140);
    noEvidence(); // One high starting loadout cannot prove either pickup.
    entry(3,2,1000,120);
    fs::last_write_time(story/"chapter-4.entry",fs::last_write_time(story/"chapter-3.entry")-std::chrono::seconds(5));
    noEvidence(); // A newer run has overwritten the start but not the end.
    entry(4,10,1400,140);
    noEvidence(); // Impossible two-vessel jump.
    entry(4,10,1200,140);
    std::ofstream(story/"chapter-4.entry",std::ios::binary)<<"truncated";
    noEvidence();
    entry(4,10,1200,140);
    museum();
    REQUIRE(strstr(p.health,"Found") && strstr(p.mana,"Found") && strstr(p.chapter,"100 percent"));
    const auto migrated=contents(record);
    REQUIRE(fs::remove(story/"chapter-4.entry"));
    museum();
    REQUIRE(contents(record)==migrated && strstr(p.total,"2 of 8"));
    // Health changed, mana did not. Current HP and spent spell points are irrelevant.
    entry(2,1,800,100);
    entry(3,2,1000,100);
    // An early token save still has the health vessel on the ground.
    auto early=packet(2,true);
    writeWord(early,0x434,1);
    writeWord(early,0x448,302);
    writeWord(early,0x42c,800);
    checksum(early);
    const auto slot=root/"UDATA"/"5451000b"/"early";
    REQUIRE(fs::create_directories(slot));
    std::ofstream(slot/"SAVEDGAME.DAT",std::ios::binary).write(
        reinterpret_cast<const char *>(early.data()),early.size());
    REQUIRE(fs::remove(record));
    story_init(root.c_str());
    story_chapter_progress(1,&p);
    REQUIRE(strstr(p.health,"Found") && strstr(p.mana,"Missing") && strstr(p.chapter,"50 percent"));
    level(2,1);
    story_vessel_collected(372);
    story_init(root.c_str());
    story_chapter_progress(1,&p);
    REQUIRE(strstr(p.mana,"Found") && strstr(p.chapter,"100 percent"));
    fs::remove_all(root);
    guest.fill(0);
}
int main() {
    const auto root=fs::temp_directory_path()/("ed-ngplus-"+std::to_string(GetCurrentProcessId()));
    REQUIRE(fs::create_directory(root));
    const auto story=root/"Story";
    testVessels(root/"collection");
    testLegacyEntries(root/"legacy");
    story_init(root.c_str());
    REQUIRE(!story_plus_available() && !story_request_plus() && !boss_rush_request());
    char name[60]="Dearborn Outskirts";
    story_label_save(name);
    REQUIRE(!strcmp(name,"Dearborn Outskirts"));
    story_label_slot(name,"Dearborn Outskirts (15 Dec)");
    REQUIRE(!strcmp(name,"Dearborn Outskirts"));
    story_label_slot(name,"NG+ Dearborn Outskirts (15 Dec)");
    REQUIRE(!strcmp(name,"NG+ Dearborn Outskirts"));
    strcpy_s(name,"Dearborn Outskirts");
    level(1,0);
    testSkip();
    auto regular=packet(1,true);
    story_store_checkpoint(regular.data());
    auto before=contents(story/"checkpoint.dat");
    REQUIRE(!before.empty() && story_recovery_count()==1);
    level(10,12);
    REQUIRE(!story_plus_available()); // Entering the lair doesn't count.
    gear(7)=gear(17)=gear(13)=gear(35)=1;
    spell(1)=spell(10)=1;
    mem<int16_t>(0x163614)=21; mem<int16_t>(0x163616)=5;
    mem(0x165a08c)=1;
    REQUIRE(!story_campaign_finished());
    REQUIRE(!story_plus_available());
    mem(0x165a08c)=0;
    REQUIRE(!story_campaign_finished());
    REQUIRE(story_plus_available());
    guest.fill(0);
    story_init(root.c_str());
    testRush(root);
    REQUIRE(story_request_plus() && !story_begin_requested());
    mem(0x16040a4)=15; mem(0x16040a8)=1; gear(15)=1;
    mem(0x162aa4+80*17)=8;
    level(1,0);
    story_label_save(name);
    REQUIRE(!strcmp(name,"NG+ Dearborn Outskirts"));
    char text[48];
    story_loadout_caption(text,sizeof(text));
    REQUIRE(!strcmp(text,"3 weapons    2 spells"));
    REQUIRE(gear(7) && gear(17) && gear(13) && !gear(15) && !gear(35) && !gear(25));
    REQUIRE(mem(0x16040a4)==17 && mem(0x16040a8)==7);
    REQUIRE(mem<int16_t>(0x163614)==18 && mem<int16_t>(0x163616)==8);
    REQUIRE(spell(1) && spell(10) && !spell(2) && story_book_available(0));
    REQUIRE(!mem<unsigned char>(0x1628d9f) && !mem(0x163d2a0));
    for (unsigned id:{4u,7u,13u,25u,201u,210u}) REQUIRE(story_quest_item(id)==0xffff);
    for (unsigned id:{101u,300u,331u,370u}) REQUIRE(story_quest_item(id)==id);
    REQUIRE(story_duplicate_weapon(4,0) && story_quest_item(4)==7 && !gear(4));
    REQUIRE(story_quest_item(7)==0xffff && story_duplicate_weapon(15,8));
    REQUIRE(mem<int16_t>(0x163614)==26 && !gear(15));
    REQUIRE(story_duplicate_spell(1) && story_quest_item(201)==201 && story_quest_item(210)==0xffff);
    REQUIRE(!story_duplicate_spell(5));
    spell(5)=1;
    REQUIRE(story_quest_item(205)==205);
    REQUIRE(!story_duplicate_weapon(23,0));
    gear(23)=1; story_weapon_upgraded(23);
    gear(24)=1; story_weapon_upgraded(24);
    REQUIRE(!gear(23) && story_quest_item(23)==24 && story_duplicate_weapon(23,3));
    auto manual=packet(1,true);
    REQUIRE(manual[24]==123);
    story_store_checkpoint(manual.data());
    REQUIRE(story_can_retry() && story_recovery_count()==2);
    REQUIRE(contents(story/"checkpoint.dat")==before);
    REQUIRE(!contents(story/"plus-checkpoint.dat").empty());
    auto chapter=packet(1,false);
    REQUIRE(!story_remember_entry(chapter.data()) && !fs::exists(story/"chapter-1.entry"));
    story_init(root.c_str());
    REQUIRE(story_recovery_count()==2 && story_request_recovery(1) && story_begin_requested());
    story_unpack_plus(guest.data()+0x160aae0);
    REQUIRE(story_quest_item(4)==7 && story_quest_item(201)==201 && story_quest_item(210)==0xffff);
    story_weapon_removed(4); REQUIRE(story_quest_item(4)==0xffff);
    story_unpack_plus(manual.data());
    REQUIRE(story_quest_item(4)==7);
    for (auto pair: {std::pair<unsigned,unsigned>{2,1},{3,2},{4,10},{6,3},{7,4},{8,11},{9,5},{10,12}}) {
        mem(0x16040a8)=4;
        level(pair.first,pair.second);
        REQUIRE(story_equipment_slot(4)==7 && mem(0x16040a8)==7);
        auto next=packet(pair.first,false);
        story_unpack_plus(next.data());
        REQUIRE(story_quest_item(4)==7 && story_quest_item(7)==0xffff);
    }
    REQUIRE(story_duplicate_weapon(7,0) && story_quest_item(7)==7);
    REQUIRE(story_campaign_finished());
    story_unpack_plus(regular.data());
    REQUIRE(!story_campaign_finished());
    REQUIRE(story_quest_item(4)==4 && !story_book_available(0) && !story_duplicate_spell(1));
    story_pack_plus(manual.data(),unsigned(manual.size()));
    checksum(manual);
    REQUIRE(manual==regular && story_equipment_slot(4)==4);
    REQUIRE(story_request_chapter(0) && story_begin_requested());
    REQUIRE(!story_book_available(0) && !story_duplicate_weapon(4,0));
    auto bad=packet(1,true);
    writeWord(bad,0x430,0xffffffff); checksum(bad);
    auto unchanged=bad;
    story_pack_plus(bad.data(),unsigned(bad.size()));
    REQUIRE(bad==unchanged);
    story_unpack_plus(bad.data());
    REQUIRE(!story_book_available(0));
    for (unsigned i=0;i<12;++i) mem(0x16041e4+4*i)=0;
    survival=1;
    REQUIRE(!story_book_available(0));
    for (unsigned id : {0,1,3,4,10}) {
        mem(0x16041e4+4*id)=1;
        REQUIRE(story_book_available(0));
        survival=0;
        REQUIRE(!story_book_available(0));
        mem(0x16041e4+4*id)=0;
        survival=1;
    }
    survival=0;
    std::ofstream(story/"new-game-plus.dat",std::ios::binary)<<"bad";
    story_init(root.c_str());
    REQUIRE(!story_plus_available());
    guest.fill(0);
    awards.set(8); awards.set(14); awards.set(15);
    story_init(root.c_str());
    REQUIRE(story_plus_available() && story_request_plus() && !story_begin_requested());
    level(1,0);
    REQUIRE(gear(7) && gear(25) && spell(11) && !gear(4) && !gear(15));
    for (const char *name:{"new-game-plus.dat","checkpoint.dat","plus-checkpoint.dat","chapters.dat","vessels.dat"})
        fs::remove(story/name);
    fs::remove(story); fs::remove(root);
    std::puts("New Game+, Boss Rush, vessel tracking, inventory and save isolation passed.");
}

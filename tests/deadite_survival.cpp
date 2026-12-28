// Run the same mission builder and progress code used by the Arcade hooks.
// No Xbox data or live save directory is needed.
#include "survival.h"
#include "sound_event.h"
#include "cheat_codes.h"
#include "survival_pages.h"
#include "sword_lightning.h"
#include "survival_music.h"
static bool musicActive;
extern "C" void survival_music_start(unsigned) { musicActive=true; }
extern "C" void survival_music_stop() { musicActive=false; }
#include "survival_arena.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Line %d: %s\n",__LINE__,#x); return 1; } } while(0)
static std::array<unsigned char,0x1680000> guest{};
template<class T=unsigned> T &mem(unsigned address) {
    return *reinterpret_cast<T *>(guest.data()+address);
}
extern "C" ptrdiff_t xbox_GetMemoryOffset() { return reinterpret_cast<ptrdiff_t>(guest.data()); }
static unsigned cheatMask;
extern "C" unsigned recomp_debug_cheats() {return cheatMask;}
static unsigned kills,seconds,events;
extern "C" void achievements_survival(unsigned k,unsigned s) { kills=k; seconds=s; ++events; }
static std::string display(int line=-1) {
    char text[64];
    if (line<0) survival_hud(text,sizeof text);
    else survival_caption(unsigned(line),text,sizeof text);
    return text;
}
// Synthetic retail-layout cell with both an object reference and a trigger.
// Ensure reindexing doesn't discard unrelated geometry or dynamic actor links.
static int checkArenas() {
    using namespace survival;
    CHECK(!strcmp(survival_name(1),"University"));
    CHECK(!arena(6).colliderCount && !arena(7).colliderCount);
    CHECK(!activeArena());
    // Walk south from the street through the campus opening, then along
    // the bus. The seals should be at the far exits, past both routes.
    auto crosses=[](const Gate &g,float x,float z,float endZ) {
        return g.z==g.z2 && g.x<=x && x<=g.x2 && endZ<=g.z && g.z<=z;
    };
    const auto &campus=arena(1);
    bool alley=false,street=false,arch=false,bus=false,walkway=false;
    for (unsigned k=0;k<campus.count;++k) {
        const auto &g=campus.gates[k];
        CHECK(!crosses(g,2056,1140,920) && !crosses(g,1890,1140,965));
        CHECK(!(g.x==g.x2 && 1880<g.x && g.x<2056 && g.z<1140 && g.z2>1140));
        alley|=g.x==g.x2 && g.x==1950 && g.z<=1296 && g.z2>=1344;
        street|=crosses(g,2230,1300,1200);
        arch|=crosses(g,2160,912,846);
        bus|=crosses(g,1890,960,912);
        walkway|=crosses(g,1970,912,800);
    }
    CHECK(alley && street && arch && bus && walkway);
    const auto &roadGate=arena(10).gates[0];
    CHECK(crosses(roadGate,1584,2229,2185) && crosses(roadGate,1680,2229,2185));
    for (unsigned stage=0;stage<survival_count();++stage) {
        const auto &a=arena(stage);
        CHECK(a.waveLimit>=14 && a.waveLimit<=maxEnemies && a.waveLimit<=a.spawnCount);
        for (unsigned i=0;i<a.spawnCount;++i) for (unsigned j=0;j<i;++j) {
            const float dx=a.spawns[i].x-a.spawns[j].x, dz=a.spawns[i].z-a.spawns[j].z;
            CHECK(dx*dx+dz*dz>=14*14);
        }
    }
    CHECK(arena(9).count==1 && arena(9).gates[0].collider==115);
    CHECK(arena(9).start.z<arena(9).gates[0].z-20);
    constexpr unsigned world=0x40000,hulls=0x41000,cell=0x48000,list=0x49000,points=0x4a000;
    mem(world+60)=hulls; mem(world+80)=cell; mem(world+84)=list;
    mem(world+88)=0x10001; mem(world+92)=1; mem(world+48)=list+64;
    mem(world+16)=207; mem(hulls+24)=0x106; mem(hulls+28)=points; mem(hulls+32)=32;
    mem<float>(hulls)=16; mem<float>(hulls+16)=16;
    mem(cell)=0x53; mem(cell+4)=0x00500007; mem(cell+8)=2;
    mem<uint16_t>(list)=0x1001; mem<uint16_t>(list+2)=0xb000;
    mem<uint16_t>(list+4)=1; // missing terminator must fail without a partial edit
    CHECK(!prepareArena(8,world) && mem(hulls+32)==32 && mem(cell)==0x53);
    mem<uint16_t>(list+4)=0;
    CHECK(prepareArena(8,world));
    CHECK(mem(hulls+32)==0 && mem<float>(hulls+8)>40);
    CHECK((mem(cell)&255)==0x53 && mem(cell+4)==0x00500007 && mem(cell+8)==2);
    const auto offset=list+2*(mem(cell)>>8);
    CHECK(mem<uint16_t>(offset)==0x1001 && mem<uint16_t>(offset+2)==0x5000);
    CHECK(!mem<uint16_t>(offset+4));
    constexpr unsigned nav=0x4b000;
    mem(world+36)=127; mem(world+100)=nav;
    mem(nav+127*20)=0xabcdef;
    for (unsigned stage:{1,3,9,10}) {
        const auto &a=arena(stage);
        mem(world+16)=a.colliderCount;
        for (unsigned k=0;k<a.count;++k) {
            const auto h=hulls+36*a.gates[k].collider;
            mem(h+24)=0x104; mem(h+28)=points+32*k; mem(h+32)=4;
        }
        mem(cell)=0x53; mem(cell+8)=1;
        mem<uint16_t>(list)=uint16_t(0x5000+(stage==3 ? 437 : stage==10 ? 400 : a.gates[0].collider));
        mem<uint16_t>(list+2)=0;
        CHECK(prepareArena(stage,world));
        CHECK(mem(cell+8)==0 && mem(cell)==0x53);
        if (stage==3) for (unsigned id:{436,437,438}) CHECK(mem(hulls+id*36+32)&2);
        if (stage==10) CHECK(mem(hulls+400*36+32)&2);
        if (stage==1 || stage==3) CHECK(mem(world+36)==127 && !mem(nav));
        if (stage==9) {
            CHECK(mem(hulls+115*36+32)==0 && mem<float>(hulls+115*36+20)>700);
            CHECK(mem(world+36)>0 && mem(world+36)<127 && mem(nav+127*20)==0xabcdef);
            bool leftBay=false,rightBay=false,rear=false;
            for(unsigned i=0;i<mem(world+36);++i) {
                const float x=mem<float>(nav+20*i), z=mem<float>(nav+20*i+8);
                leftBay|=x>690 && x<730 && z>480 && z<526;
                rightBay|=x>744 && x<767 && z>480 && z<526;
                rear|=x>800 && z<460;
            }
            CHECK(leftBay && rightBay && rear);
        }
    }
    // A one-node boss map must never write past its original BIN block
    // or overlap the mission when reserving room for a perimeter route.
    mem(world+36)=1; mem(world+100)=nav;
    mem(0x161ae08)=0x50000;
    mem<uint16_t>(0x161ade8)=425;
    mem(0x50000+2*routeOffsetWords-4)=0xaabbccdd;
    CHECK(prepareArena(6,world) && mem(world+36)==1 && mem(world+100)==nav);
    mem<uint16_t>(0x161ade8)=3425;
    CHECK(prepareArena(6,world) && mem(world+36)>1);
    CHECK(mem(world+100)==0x50000+2*routeOffsetWords);
    CHECK(mem(0x50000+2*routeOffsetWords-4)==0xaabbccdd);
    mem(world+36)=42; mem(world+100)=nav;
    mem(world+16)=arena(1).colliderCount;
    CHECK(prepareArena(1,world) && mem(world+36)<42);
    bool turn=false,byBus=false,farSide=false,behindBus=false;
    for(unsigned i=0;i<mem(world+36);++i) {
        const float x=mem<float>(nav+20*i), z=mem<float>(nav+20*i+8);
        turn|=x<1920 && z>1100;
        byBus|=x>1847 && x<1920 && z<1000;
        farSide|=x<1828 && z<998;
        behindBus|=x<1828 && z>1048;
    }
    CHECK(turn && byBus && farSide && behindBus);
    const Point road{1896,39,966},quad{1982,39,952};
    CHECK(approachLength(1,road,quad)>400);
    CHECK(approachLength(1,road,quad)==approachLength(1,quad,road));
    CHECK(approachLength(9,road,quad)<90);
    // Same map and graphics block as the campaign. Only a Survival load can
    // suppress the planks, and the first vertex must be an exact match.
    constexpr unsigned fx=0x80000, bytes=0xda72c0, boards=fx+0x2367f0;
    memcpy(guest.data()+fx,"FXMF",4);
    mem(boards)=0x44566f52; mem(boards+12)=0xaabbccdd;
    survival_graphics(guest.data()+fx,bytes);
    CHECK(mem(boards)==0x44566f52);
    CHECK(survival_begin(9) && !activeArena());
    survival_map();
    CHECK(musicActive && !activeArena());
    survival_graphics(guest.data()+fx,bytes-1);
    CHECK(mem(boards)==0x44566f52);
    survival_graphics(guest.data()+fx,bytes);
    CHECK(!mem(boards) && mem(boards+12)==0xaabbccdd);
    survival_leave();
    CHECK(!musicActive);
    return 0;
}
// Drive the actual loadout, damage and perk code against synthetic guest
// memory. Exercise every native field we modify before a player retries.
static int checkPageInput() {
    using Input=survival::PageInput;
    constexpr uint64_t t=50000, shown=t+Input::leadMs+Input::fadeMs;
    Input input;
    // An input poll can run before the first displayed frame.
    CHECK(!input.poll(t-700,0));
    CHECK(!input.poll(t-100,Input::take));
    CHECK(input.present(t)==0);
    CHECK(!input.poll(t,0));
    CHECK(input.present(shown-1)==1199 && !input.poll(shown-1,Input::next));
    CHECK(input.present(shown)==1200 && !input.poll(shown,Input::next));
    CHECK(!input.poll(shown+10,Input::next)); // carried movement
    CHECK(!input.poll(shown+20,0));
    CHECK(input.poll(shown+40,Input::previous)==Input::previous);
    CHECK(!input.poll(shown+45,Input::previous));
    CHECK(!input.poll(shown+60,0));
    CHECK(input.poll(shown+85,Input::take)==Input::take);

    // Held or repeatedly tapped attacks can outlast the entire fade. An
    // early press after release restarts the quiet interval for both buttons.
    for (unsigned attack:{unsigned(Input::take),unsigned(Input::reroll)}) {
        for (unsigned interval:{4u,16u,33u,80u}) {
            input=Input{};
            for (unsigned dt=0;dt<3600;dt+=interval) {
                input.present(t+dt);
                const bool press=dt<1850 || (dt/160)%2==0;
                CHECK(!input.poll(t+dt,press ? attack : 0));
            }
            CHECK(input.waiting);
            const uint64_t end=t+3650;
            CHECK(!input.poll(end,0));
            CHECK(!input.poll(end+349,0));
            CHECK(!input.poll(end+350,Input::take|Input::reroll));
            CHECK(!input.poll(end+365,0));
            CHECK(!input.poll(end+715,0) && !input.waiting);
            CHECK(input.poll(end+735,attack)==attack);
            CHECK(!input.poll(end+760,attack));
        }
    }
    // With no combat carry-over a single fresh tap is enough.
    input=Input{};
    input.present(t);
    CHECK(!input.poll(t,0));
    input.present(shown);
    CHECK(!input.poll(shown,0));
    CHECK(input.poll(shown+16,Input::take)==Input::take);
    return 0;
}

static int checkPages() {
    using namespace survival;
    using P=Power;
    constexpr unsigned ash=0x7000,enemy=0x7400,stats=0x7800;
    mem(0x16d5d0)=1;
    mem(0x1619bdc)=ash; mem(0x1619bd8)=stats;
    auto &hp=mem<int16_t>(ash+0x110), &cap=mem<int16_t>(stats+0xfc);
    auto &mana=mem<float>(0x16041c0), &maxMana=mem<float>(0x16041c4);
    hp=550; cap=800; mana=23; maxMana=100;
    auto owns=[](unsigned id)->unsigned& { return mem(0x1603dc0+4*id); };
    auto rounds=[](unsigned pool){ return mem<int16_t>(0x163604+16*pool)+mem<int16_t>(0x163606+16*pool); };
    mem(0x16040a4)=mem(0x16040ac)=15; mem(0x16040a8)=4;
    owns(4)=owns(15)=1;
    mem(0x162aa4+15*80)=2; mem(0x162aa4+17*80)=8;
    mem(0x163610)=1; mem<int16_t>(0x163614)=34; mem<int16_t>(0x163616)=2;
    // Test a fixed random stream independently of the upgrade offers.
    Book loot;
    unsigned lastItem=0;
    bool found[371]{};
    for (int i=0;i<1024;++i) {
        const auto drop=loot.rollDrop(lastItem);
        CHECK(drop.item!=lastItem && drop.item<=370);
        CHECK(drop.item==101 ? drop.quantity==8 :
              (drop.item==370 || (drop.item>=200 && drop.item<=210)) && drop.quantity==1);
        found[lastItem=drop.item]=true;
    }
    for (int id:{101,200,201,203,204,205,206,210,370}) CHECK(found[id]);
    hp=cap;
    for (int i=0;i<256;++i) CHECK(loot.rollDrop(0).item!=370);
    hp=550;
    Book b;
    b.apply({P::insurance}); b.apply({P::focus});
    CHECK(hp==750 && cap==1000 && mana==125 && maxMana==125);
    b.apply({P::bloodMoney}); b.apply({P::survivor}); mana=1;
    b.harvest(2); b.harvest(2);
    CHECK(hp==800 && mana==9);
    b.apply({P::apprentice,3}); b.apply({P::shop,25});
    CHECK(mem(0x16041e4+12)==1 && mana==125 && owns(25) && rounds(7)==120);
    bool gatling=false;
    for (int i=0;i<256;++i) {
        const auto drop=b.rollDrop(101);
        CHECK(drop.item!=370 && drop.item!=101); // Blood Money, last drop was shells
        if (drop.item==107) { CHECK(drop.quantity==30); gatling=true; }
    }
    CHECK(gatling);
    b.apply({P::pact});
    CHECK(hp==750 && cap==750 && b.strike(19,40,enemy,ash)==80);
    b.apply({P::groovy}); b.apply({P::boomstick}); b.apply({P::buck});
    CHECK(b.strike(4,100,enemy,ash)==120 && b.strike(0,100,enemy,ash)==115);
    CHECK(b.strike(38,40,enemy,ash)==46 && b.strike(45,40,enemy,ash)==48);
    CHECK(b.strike(0,40,enemy,enemy)==40 && b.defend(100)==92);
    b.apply({P::king}); CHECK(b.defend(1200)==0 && b.savedOnce && hp==400);
    CHECK(b.defend(900)==0); b.grace=0; CHECK(b.defend(900)>400);
    b.apply({P::steel}); // Can't jump from the starter saw to diamond.
    CHECK(!b.rank(P::steel) && owns(4) && !owns(7));
    b.apply({P::sharpen});
    CHECK(owns(5) && !owns(4) && b.strike(6,100,enemy,ash)==180);
    CHECK(b.strike(47,150,enemy,ash)==180 && b.strike(6,100,enemy,enemy)==100);
    b.apply({P::motor});
    CHECK(owns(6) && !owns(5) && b.strike(6,100,enemy,ash)==216);
    b.apply({P::drum}); b.apply({P::steel}); b.apply({P::buckshot}); b.apply({P::fire});
    CHECK(!owns(6) && b.strike(6,100,enemy,ash)==240 && b.strike(10,3,enemy,ash)==8);
    CHECK(mem(0x16040a4)==17 && mem(0x16040a8)==7 && mem(0x16040ac)==17);
    CHECK(!owns(4) && !owns(15) && owns(7) && owns(17) && rounds(1)==76 && rounds(2)==12 && rounds(3)==12);
    b.restore();
    CHECK(hp==550 && cap==800 && mana==23 && maxMana==100 && !b.savedOnce);
    CHECK(!owns(7) && !owns(17) && !owns(25) && owns(4) && owns(15));
    CHECK(mem(0x16040a4)==15 && mem(0x16040a8)==4 && mem(0x16040ac)==15);
    CHECK(!mem(0x16041e4+12) && !rounds(7) && rounds(1)==36 && !rounds(2) && !rounds(3));
    CHECK(b.strike(4,100,enemy,ash)==100 && b.defend(100)==100);
    // Only deal a weapon when its prerequisite is present. Exercise the
    // same offer path as the book, including both guaranteed rarities.
    auto offered=[&](P power,unsigned item=0u,unsigned wave=10u) {
        for (int i=0;i<512;++i) {
            Spread v{};
            v.wave=wave;
            b.deal(v,nullptr);
            for (auto c:v.choices) if (c.power==power && c.item==item) return true;
        }
        return false;
    };
    for (auto p:{P::spade,P::blade,P::electric,P::siphon,P::barrel,P::torch,P::motor,P::steel,
                 P::pistolAmmo,P::gatlingAmmo,P::grape,P::launcherAmmo}) {
        CHECK(!offered(p));
        b.apply({p});
        CHECK(!b.rank(p));
    }
    CHECK(!offered(P::drum,0,4) && offered(P::drum,0,5));
    for (unsigned id:{3,5,6,7,9,10,12,14,16,17,20,21,24}) CHECK(!offered(P::shop,id));
    for (unsigned id:{2,8,11,13,18,19,23,25,26}) {
        CHECK(offered(P::shop,id) && *itemName({P::shop,id}));
        b.apply({P::shop,id});
        CHECK(owns(id) && !offered(P::shop,id));
    }
    CHECK(!offered(P::launcherAmmo) && rounds(13)==6 && rounds(14)==6 && !rounds(15));
    CHECK(offered(P::shop,22)); b.apply({P::shop,22});
    CHECK(rounds(13)==12 && rounds(14)==12 && rounds(15)==6 && !owns(21));
    for (auto p:{P::pistolAmmo,P::gatlingAmmo,P::grape,P::launcherAmmo}) {
        CHECK(offered(p));
        b.apply({p});
    }
    CHECK(rounds(4)==48 && rounds(5)==24 && rounds(6)==24);
    CHECK(rounds(7)==120 && rounds(8)==60 && rounds(9)==60);
    CHECK(!rounds(10) && rounds(11)==18 && rounds(12)==12);
    CHECK(rounds(13)==18 && rounds(14)==18 && rounds(15)==12);
    auto &left=mem(0x16040a4), &right=mem(0x16040a8), &last=mem(0x16040ac);
    left=last=8; right=11;
    CHECK(offered(P::blade) && !offered(P::electric));
    b.apply({P::blade}); CHECK(left==9 && last==9 && !owns(8) && offered(P::electric));
    b.apply({P::electric}); CHECK(left==10 && last==10 && !owns(9));
    CHECK(b.strike(36,15,enemy,ash)==30 && b.strike(53,30,enemy,ash)==60);
    CHECK(b.strike(36,15,enemy,enemy)==15 && b.strike(9,20,enemy,ash)==20);
    b.apply({P::shop,8}); CHECK(!owns(8) && !offered(P::shop,8));
    CHECK(offered(P::siphon)); b.apply({P::siphon});
    CHECK(right==12 && !owns(11) && rounds(10)==100 && !offered(P::shop,11));
    CHECK(offered(P::spade)); b.apply({P::spade});
    CHECK(left==10 && !owns(2) && owns(3) && !offered(P::shop,2));
    left=3; CHECK(b.strike(11,50,enemy,ash)==75);
    right=23;
    CHECK(offered(P::torch)); b.apply({P::torch});
    CHECK(right==24 && !owns(23) && rounds(16)==200 && !offered(P::shop,23));
    left=last=13;
    mem<int16_t>(0x1603e54+16*13)=2;
    CHECK(offered(P::barrel)); b.apply({P::barrel});
    CHECK(left==14 && last==14 && !owns(13) && mem<int16_t>(0x1603e54+16*14)==2);
    CHECK(b.strike(9,20,enemy,ash)==30 && b.strike(40,40,enemy,ash)==60 && b.strike(41,50,enemy,ash)==75);
    CHECK(!offered(P::shop,13) && !offered(P::barrel) && offered(P::pistolAmmo));
    b.apply({P::hoard});
    CHECK(rounds(4)==96 && rounds(5)==48 && rounds(6)==48 && rounds(10)==200 && rounds(16)==300);
    CHECK(rounds(13)==24 && rounds(14)==24 && rounds(15)==18); // Shared stocks refill once.
    for (int i=0;i<4096;++i) {
        auto drop=b.rollDrop(lastItem);
        CHECK(drop.item!=lastItem && drop.item<=370 && drop.quantity);
        found[lastItem=drop.item]=true;
    }
    for (int i=4;i<=16;++i) CHECK(found[100+i]);
    b.restore();
    CHECK(left==15 && right==4 && last==15 && !mem<int16_t>(0x1603e54+16*13));
    for (int i=2;i<=26;++i) CHECK(owns(i)==unsigned(i==4 || i==15));
    for (int i=2;i<=16;++i) CHECK(!rounds(i) && !mem(0x163600+16*i));
    CHECK(!b.rank(P::electric) && offered(P::shop,8) && !offered(P::blade));
    // Exhaust the finite rewards, including the caster prerequisites.
    for (unsigned w=1;w<501;++w) {
        Spread spread{};
        spread.wave=w; spread.kills=8*w;
        b.deal(spread,nullptr);
        unsigned curses=0;
        for (auto c:spread.choices) {
            CHECK(!page(c.power).limit || c.level<=page(c.power).limit);
            curses+=page(c.power).grade==Grade::cursed;
            CHECK(c.power!=P::shop || !owns(c.item));
            CHECK(c.power!=P::apprentice || !mem(0x16041e4+4*c.item));
            CHECK(c.power!=P::pact || mem(0x16041e4+12) || mem(0x16041e4+16) || mem(0x16041e4+40));
        }
        CHECK(curses<=1);
        auto &cards=spread.choices;
        CHECK(cards[0].power!=cards[1].power && cards[0].power!=cards[2].power && cards[1].power!=cards[2].power);
        b.apply(cards[0]);
    }
    hp=0; b.restore();
    CHECK(!hp && cap==800 && rounds(1)==36 && b.spent==0 && b.harvested==0);
    guest.fill(0);
    return 0;
}
int main() {
    for (unsigned attack:{36u,53u,54u}) {
        CHECK(lightning::swordHit(10,attack));
        CHECK(!lightning::swordHit(9,attack));
    }
    CHECK(!lightning::swordHit(10,8));
    // A rotated prop should carry all three arc anchors with it.
    const float pose[]={0,1,0,0,-1,0,0,0,0,0,1,0,100,20,40,1};
    const auto edge=lightning::transform(pose);
    CHECK(edge.guard[1]>20 && edge.guard[1]<20.3f);
    CHECK(edge.middle[1]>22 && edge.middle[1]<23 && edge.tip[1]>24.9f);
    CHECK(edge.guard[0]>100 && edge.tip[2]<39);
    CHECK(checkPageInput()==0);
    CHECK(checkPages()==0);
    CHECK(checkArenas()==0);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/(L"boomstick-survival-"+std::to_wstring(GetCurrentProcessId()));
    CHECK(fs::create_directory(dir));
    survival_init(dir.c_str());
    CHECK(!survival_active() && !survival_begin(survival_count()));
    CHECK(survival_count()>=9 && survival_damage(100)==100);
    for(unsigned i=0;i<survival_count();++i) CHECK(strlen(survival_name(i))>0);
    mem(0x16d5d0)=1;
    constexpr unsigned victim=0x9800, slot=0x1620e24;
    mem<float>(victim+0x98)=1.5f;
    mem<float>(victim+0x9c)=2.f;
    mem<float>(victim+0xa0)=3.5f;
    mem(0x165a08c)=1;
    SurvivalDrop drop{};
    CHECK(!survival_cast_boost(5) && !survival_free_ammo());
    // Regular Arcade uses the same boot, but keeps its own score, native
    // scrolls, matching sprites and inventory. No Survival UI or ammo boost.
    survival_arcade_tick(1,1);
    for (int i=1;i<=4;++i) {
        survival_scored_kill(victim);
        CHECK(survival_take_drop(&drop)==(i==4));
    }
    CHECK(drop.item==205 && drop.quantity==1 && survival_cast_boost(5) && !survival_cast_boost(6));
    CHECK(!survival::counters().wave && survival::counters().speedAlpha==256);
    CHECK(!survival_active() && survival_move_scale()==1.25f);
    for (int i=0;i<165;++i) survival_arcade_tick(1,1);
    CHECK(survival::counters().speedAlpha==128);
    CHECK(survival_cast_boost(5) && survival::counters().speedAlpha==256);
    for (int i=0;i<180;++i) survival_arcade_tick(1,1);
    CHECK(!survival::counters().speedAlpha && survival_move_scale()==1.f);
    CHECK(survival_cast_boost(5));
    survival_arcade_tick(0,0);
    CHECK(!survival::counters().speedAlpha && survival_move_scale()==1.f);
    // Native strength counts updates. At 30, 60 and 120 Hz its last
    // half second should look the same, even after pausing or refreshing.
    auto &strength=mem<int32_t>(0x16042a4);
    for (float step:{1.f,.5f,.25f}) {
        strength=int32_t(30/step);
        survival_arcade_tick(step,1);
        CHECK(survival::counters().strengthAlpha==256);
        strength/=2;
        survival_arcade_tick(step,1);
        CHECK(survival::counters().strengthAlpha==128);
        survival_arcade_tick(0,1);
        CHECK(survival::counters().strengthAlpha==128);
        strength=1000;
        survival_arcade_tick(step,1);
        CHECK(survival::counters().strengthAlpha==256);
        strength=1;
        survival_arcade_tick(step,1);
        CHECK(survival::counters().strengthAlpha>0 && survival::counters().strengthAlpha<10);
        strength=0;
        survival_arcade_tick(step,1);
        CHECK(!survival::counters().strengthAlpha);
        strength=-1;
        survival_arcade_tick(step,1);
        CHECK(!survival::counters().strengthAlpha);
        survival_arcade_tick(0,0);
    }
    mem(0x16d5e4)=0x3000;
    mem(0x3018)=survival::maxMarkers; mem(0x3044)=0x4000;
    for(unsigned i=0;i<survival::maxMarkers;++i) {
        mem(0x4008+32*i)=0x12340000+i; mem(0x401c+32*i)=0xfffe;
    }
    mem(0x161ae00)=0x5000; mem(0x161ae04)=0x5100; mem(0x161ae08)=0x6000;
    // Stand-in for the native property table. Verify the selected key,
    // class, positioning and health instructions together on every wave.
    mem(0x161d984)=0x8000; mem(0x161db20)=78;
    for (unsigned model=0;model<78;++model) {
        const auto row=0x8000+120*model;
        mem(row+28)=0x13570000+model;
        mem<uint8_t>(row+33)=(model==8 || model==9) ? 8 : (model==10 || model==11) ? 6 :
            (model==12 || model==67) ? 4 : (model==55 || model==56) ? 5 : 3;
    }
    using game_audio::eventHash;
    // The same severed limb can emit every frame outside Survival too.
    CHECK(!survival_skip_sound(eventHash("BLOOD_SQUIRTS")));
    CHECK(survival_skip_sound(eventHash("BLOOD_SQUIRTS")));
    CHECK(!survival_skip_sound(eventHash("BULLET_CASE_CONC")));
    CHECK(survival_skip_sound(eventHash("BULLET_CASE_CONC")));
    for (int i=0;i<3;++i) {
        CHECK(!survival_skip_sound(eventHash("LIMB_SPLAT")));
        CHECK(!survival_skip_sound(eventHash("CHAINSAW_HIT_BODY")));
        CHECK(!survival_skip_sound(eventHash("SHOTGUN_FIRE")));
    }
    CHECK(!survival_skip_sound(eventHash("AI_RUN_CONC")));
    CHECK(!survival_skip_sound(eventHash("AI_RUN_CONC")));
    CHECK(survival_begin(6));
    survival_map();
    CHECK(strstr(&mem<char>(0x163e5a0),"BOSS1.BIN"));
    CHECK(survival_mission()<425 && mem<uint16_t>(0x5028)==4);
    CHECK(mem<uint16_t>(0x165a178)==4 && !survival::activeArena());
    CHECK(!survival_skip_sound(eventHash("AI_RUN_CONC")));
    CHECK(!survival_skip_sound(eventHash("SPELL_LIGHT_M_HIT")));
    CHECK(!survival_skip_sound(eventHash("BLOOD_SQUIRTS")));
    for (int i=0;i<24;++i) {
        CHECK(survival_skip_sound(eventHash("BLOOD_SQUIRTS")));
        CHECK(!survival_skip_sound(eventHash("LIMB_SPLAT")));
        CHECK(!survival_skip_sound(eventHash("CHAINSAW_HIT_BODY")));
        CHECK(survival_skip_sound(eventHash("AI_WALK_STONE")));
        CHECK(survival_skip_sound(eventHash("BLOODY_FEET")));
        CHECK(survival_skip_sound(eventHash("SPELL_LIGHT_M_HIT")));
        CHECK(!survival_skip_sound(eventHash("SHOTGUN_FIRE")));
        CHECK(!survival_skip_sound(eventHash("CHAINSAW_THRUST")));
    }
    const auto fresh=display();
    CHECK(survival::counters().wave==1 && !survival::counters().seconds && !survival::counters().kills);
    CHECK(fresh.find("0:00")!=std::string::npos && fresh.find("Wave 1 ")!=std::string::npos);
    unsigned dropped=0;
    for (unsigned i=1;i<=4;++i) {
        mem<uint16_t>(0x165a09c)=uint16_t(i);
        survival_scored_kill(victim);
        if (survival_take_drop(&drop)) {
            CHECK(i>=2 && !dropped);
            dropped=i;
        }
    }
    CHECK(dropped && drop.x==1.5f && drop.y==2.f && drop.z==3.5f);
    CHECK(drop.item==101 ? drop.quantity==8 : drop.item>=200 && drop.item<=210 && drop.quantity==1);
    survival_scored_kill(victim);
    CHECK(!survival_take_drop(&drop));
    mem<uint16_t>(0x165a09c)=0;
    survival_drop_allocated(slot,1);
    CHECK(survival_is_drop(slot) && !survival_is_drop(slot+0x104));
    CHECK(survival_drop_age(slot)==1 && !survival_cast_boost(3));
    CHECK(survival_cast_boost(5) && survival_cast_boost(6));
    mem(0x1628158)=1;
    for(unsigned i=0;i<10000;++i) survival_tick(3,0);
    CHECK(!events && display()==fresh);
    mem(0x1628158)=0;
    CHECK(survival_drop_age(slot)==1 && survival_move_scale()==1.25f && survival_free_ammo());
    CHECK(survival::counters().speedAlpha==256 && survival::counters().ammoAlpha==256);
    for(unsigned i=1;i<=4500;++i) {
        strength=120-int32_t(i);
        survival_tick(1,0);
        if (i==1) CHECK(survival_skip_sound(eventHash("AI_WALK_MUD")));
        if (i==2) CHECK(!survival_skip_sound(eventHash("BLOOD_SQUIRTS")) &&
                        !survival_skip_sound(eventHash("AI_RUN_CARPET")) &&
                        survival_skip_sound(eventHash("SPELL_LIGHT_M_HIT")));
        if (i==3) CHECK(!survival_skip_sound(eventHash("SPELL_LIGHT_M_HIT")));
        auto buffs=survival::counters();
        if (i==105) CHECK(buffs.strengthAlpha==128 && buffs.speedAlpha==256 && buffs.ammoAlpha==256);
        if (i==120) CHECK(!buffs.strengthAlpha && survival_free_ammo() && survival_move_scale()==1.25f);
        if (i==165) CHECK(buffs.speedAlpha==128 && survival_move_scale()==1.25f);
        if (i==180) CHECK(!buffs.speedAlpha && survival_move_scale()==1.f);
        if (i==270) CHECK(buffs.ammoAlpha==256 && survival_free_ammo());
        if (i==285) CHECK(buffs.ammoAlpha==128 && survival_free_ammo());
        if (i==300) CHECK(!buffs.ammoAlpha && !survival_free_ammo());
        if (i==600) CHECK(survival_drop_age(slot)==SURVIVAL_DROP_TICKS);
    }
    survival_drop_allocated(slot,0);
    CHECK(!survival_is_drop(slot));
    mem(0x165a08c)=0;
    for(unsigned i=0;i<9000;++i) survival_tick(.5f,0);
    CHECK(events==1 && seconds==300);
    CHECK(survival::counters().seconds==300 && survival::counters().kills==0);
    mem<uint16_t>(0x165a09c)=2;
    survival_tick(1,0);
    CHECK(display().find("Kills 2 ")!=std::string::npos);
    mem<uint16_t>(0x165a09c)=0xffff;
    survival_tick(1,0);
    CHECK(display().find("Kills 2 ")!=std::string::npos);
    CHECK(survival::counters().wave==1 && survival::counters().kills==2);
    CHECK(survival_cast_boost(5) && survival_cast_boost(6));
    survival_finish(1);
    CHECK(!musicActive);
    CHECK(survival_move_scale()==1.f && !survival_free_ammo());
    CHECK(!survival::counters().wave && !survival::counters().seconds && !survival::counters().kills);
    survival_finish(0);
    survival_leave();
    CHECK(!survival_active() && survival_take_results() && !survival_take_results());
    CHECK(display(1).find("5:00")!=std::string::npos && display(2).find("Bronze")!=std::string::npos);
    CHECK(display(4).find("alive")!=std::string::npos);
    // Read a clean profile, then reopen the records after leaving at five
    // minutes. Best values must be visible but never seed the new run.
    const auto other=dir/L"empty";
    CHECK(fs::create_directory(other));
    survival_init(other.c_str());
    char preview[80];
    survival_preview(6,preview,sizeof preview);
    CHECK(strstr(preview,"Gold 15 min") && !strstr(preview,"2 kills"));
    CHECK(fs::remove(other));
    survival_init(dir.c_str());
    survival_preview(6,preview,sizeof preview);
    CHECK(strstr(preview,"2 kills") && strstr(preview,"5:00"));
    CHECK(survival_begin(survival_selected()));
    survival_map();
    survival_mission();
    CHECK(display()==fresh);
    CHECK(!survival::counters().speedAlpha && !survival::counters().ammoAlpha);
    CHECK(display(3).find("5:00")!=std::string::npos);
    survival_tick(3,0); survival_finish(0); survival_leave();
    CHECK(survival_take_results() && display(1).find("0:00")!=std::string::npos);
    CHECK(display(3).find("5:00")!=std::string::npos);
    CHECK(survival_begin(7));
    survival_map(); survival_mission();
    CHECK(display(3).find("5:00")==std::string::npos);
    // 30 simulation ticks per second. Unpaused time only, and no medal
    // early even by a single frame.
    for(unsigned i=1;i<=27000;++i) {
        survival_tick(1,0);
        if (i==17999) CHECK(display(2).find("Bronze")!=std::string::npos);
        if (i==18000) CHECK(display(2).find("Silver")!=std::string::npos && seconds==600);
        if (i==26999) CHECK(display(2).find("Silver")!=std::string::npos);
    }
    CHECK(display(2)=="Gold medal" && seconds==900);
    using namespace survival;
    unsigned last=0;
    unsigned totalKills=0, lastDrop=0, lastLoot=0;
    mem(0x165a08c)=1;
    bool seen[78]={};
    auto command=[](unsigned offset){return mem<uint16_t>(0x6000+2*offset);};
    for(unsigned wave=1;wave<=10000;++wave) {
        const unsigned n=mem<uint16_t>(0x165a178);
        CHECK(n==std::min(18u,4+2*(wave-1)) && mem<uint16_t>(0x165a09c)==0);
        const unsigned start=mem<uint16_t>(0x5100+3*2);
        bool used[78]={};
        for(unsigned j=0;j<n;++j) {
            const unsigned spawn=start+8*j;
            const unsigned props=start+8*n+12*j;
            const unsigned model=command(props+2);
            CHECK(command(spawn)==0x8000 && command(spawn+1)==j+1);
            CHECK(command(props)==0x8009 && command(props+1)==2 && command(props+3)==0x1357);
            CHECK(command(props+4)==j+1 && command(props+6)==0x8009 && command(props+8)>0);
            CHECK(model<78 && !used[model]);
            used[model]=seen[model]=true;
            CHECK(command(spawn+3)==mem<uint8_t>(0x8000+120*model+33));
            if (j==0) CHECK(model>=26 && model<=46);
            if (j==1) CHECK(model==34 || model==35 || model==47 || model==48 ||
                            model==49 || model==51 || model==52);
        }
        CHECK((used[8]||used[9])==(wave>=2));
        if (wave==4) CHECK(used[56]);
        if (wave==6) CHECK(used[67]);
        if (wave==8) CHECK(used[10]);
        if (wave==14) CHECK(used[55] && used[12]);
        const int damage=survival_damage(100);
        CHECK(damage>=100 && damage>=int(last) && damage<=300);
        last=damage;
        CHECK(survival_damage(-1)==-1);
        // The drop schedule spans waves even though the native kill count resets.
        for (unsigned k=1;k<=n;++k) {
            mem<uint16_t>(0x165a09c)=uint16_t(k);
            survival_scored_kill(victim);
            const unsigned gap=++totalKills-lastDrop;
            CHECK(gap<=(lastDrop ? 7u : 4u));
            if (survival_take_drop(&drop)) {
                CHECK(gap>=(lastDrop ? 3u : 2u) && drop.item!=lastLoot);
                lastDrop=totalKills;
                lastLoot=drop.item;
                CHECK(!survival_take_drop(&drop));
            }
        }
        mem<uint16_t>(0x161ae6a)=2;
        survival_advance(0x161ae68);
        mem<uint16_t>(0x161ae6a)=3;
        Spread pick{};
        CHECK(survival_reading() && readBook(pick) && pick.wave==wave && pick.selected==0);
        CHECK(pick.choices[0].power!=pick.choices[1].power && pick.choices[0].power!=pick.choices[2].power &&
              pick.choices[1].power!=pick.choices[2].power);
        if (!(wave%5)) {
            bool found=false;
            for (auto c:pick.choices) found|=page(c.power).grade==(wave%10 ? Grade::rare : Grade::legendary);
            CHECK(found);
        }
        if (wave==1) {
            const auto clock=display();
            for (int k=0;k<120;++k) survival_tick(2,0);
            survival_advance(0x161ae68);
            CHECK(display()==clock && survival_hold() && pick.rerolls==3);
            CHECK(turnPage(Action::previous) && readBook(pick) && pick.selected==2);
            CHECK(turnPage(Action::next) && readBook(pick) && !pick.selected);
        }
        // Spend twice immediately, carry the last into wave two. Kills never refill them.
        CHECK(pick.rerolls==(wave==1 ? 3u : wave==2 ? 1u : 0u));
        if (!pick.rerolls) CHECK(!turnPage(Action::reroll));
        while (pick.rerolls>(wave==1 ? 1u : 0u)) {
            auto old=pick;
            CHECK(turnPage(Action::reroll) && !turnPage(Action::take) && survival_hold());
            CHECK(readBook(pick) && pick.rerolls+1==old.rerolls && pick.edition>old.edition);
            for(auto x:pick.choices) for (auto y:old.choices) CHECK(x.power!=y.power);
        }
        const bool second=pick.kills/50!=(pick.kills-n)/50;
        CHECK(pick.twoLeft()==second);
        CHECK(survival::counters().wave==wave && survival::counters().kills==pick.kills);
        CHECK(pick.milestone==(second ? pick.kills/50*50 : 0));
        CHECK(turnPage(Action::take) && !turnPage(Action::take));
        if (second) {
            const auto before=pick;
            CHECK(survival_hold() && readBook(pick) && !pick.twoLeft());
            CHECK(pick.claimed==before.selected && pick.selected!=pick.claimed && pick.wave==wave);
            CHECK(pick.rerolls==before.rerolls && pick.edition>before.edition);
            CHECK(turnPage(Action::previous) && readBook(pick) && pick.selected==2);
            CHECK(turnPage(Action::next) && readBook(pick) && pick.selected==1);
            CHECK(turnPage(Action::take) && !turnPage(Action::take));
        }
        CHECK(!survival_hold() && !survival_reading());
        survival_advance(0x161ae68);
        CHECK(mem<uint16_t>(0x161ae6a)==0 && mem<uint16_t>(0x161ae14)<=425+3000);
    }
    for (int model : {8,9,10,11,12,28,36,38,39,41,46,49,52,53,55,56,67}) CHECK(seen[model]);
    CHECK(kills>=250 && last>100 && lastDrop>0);
    mem(0x165a08c)=0;
    CHECK(display().find("Wave 10001")!=std::string::npos);
    survival_finish(0); survival_leave();
    CHECK(survival_take_results());
    CHECK(survival_begin(6));
    survival_map(); survival_mission();
    const unsigned before=events;
    for(unsigned i=0;i<5000;++i) survival_tick(6,1);
    survival_finish(1); survival_leave();
    CHECK(events==before && survival_take_results());
    CHECK(display(3).find("5:00")!=std::string::npos && display(4).find("Assisted")!=std::string::npos);
    CHECK(survival_begin(7));
    survival_map(); survival_mission();
    CHECK(display()==fresh && survival_damage(100)==100);
    CHECK(display(3).find("15:00")!=std::string::npos);
    survival_finish(0); survival_leave();
    CHECK(survival_take_results());
    // A longer Cheated medal has a separate record. It cannot displace
    // an existing clean Bronze or turn an achievement on when toggled off.
    const unsigned beforeCheats=events;
    cheatMask=CHEAT_SPEED|CHEAT_HORDE;
    CHECK(survival_begin(6));
    survival_map(); survival_mission();
    CHECK(survival_move_scale()>1.f && display(0).find("Cheated")!=std::string::npos);
    cheatMask=0;
    for (int i=0;i<4500;++i) survival_tick(6,0);
    survival_finish(1); survival_leave();
    CHECK(survival_take_results() && display(2).find("Gold")!=std::string::npos);
    CHECK(events==beforeCheats && display(0).find("Cheated")!=std::string::npos);
    survival_init(dir.c_str());
    survival_preview(6,preview,sizeof preview);
    CHECK(strstr(preview,"Clean") && strstr(preview,"Bronze") && strstr(preview,"5:00") && !strstr(preview,"15:00"));
    survival_cheat_preview(6,preview,sizeof preview);
    CHECK(strstr(preview,"Cheated") && strstr(preview,"Gold") && strstr(preview,"15:00"));
    survival_cheat_preview(7,preview,sizeof preview); CHECK(!*preview);
    CHECK(survival_begin(6)); survival_map(); survival_mission();
    CHECK(display()==fresh);
    survival_mark_cheats(); survival_finish(0); survival_leave();
    CHECK(survival_take_results() && display(0).find("Cheated")!=std::string::npos);
    CHECK(display(3).find("15:00")!=std::string::npos);
    cheatMask=CHEAT_BLOOD|CHEAT_HEADS;
    CHECK(survival_begin(6)); survival_map(); survival_mission();
    CHECK(display()==fresh && display(0).find("Clean")!=std::string::npos);
    for (int i=0;i<1500;++i) survival_tick(6,0);
    survival_finish(0); survival_leave();
    CHECK(survival_take_results() && events>beforeCheats);
    cheatMask=0;
    // Outdoor missions, with Ash standing on a scheduled marker.
    // Check native slot/locator IDs and the script size through many rotations.
    for (unsigned stage:{9,1}) {
        mem(0x16d5e4)=0x40000; mem(0x40000+16)=survival::arena(stage).colliderCount;
        mem(0x40000+24)=survival::maxMarkers; mem(0x40000+68)=0x4000;
        mem(0x48000)=0x53; mem(0x48008)=0; mem<uint16_t>(0x49000)=0;
        mem(0x1619bdc)=0x7000;
        CHECK(survival_begin(stage));
        survival_map(); survival_mission();
        CHECK(mem<uint16_t>(0x165a178)==6);
        for (unsigned wave=2;wave<=80;++wave) {
            const auto &a=survival::arena(stage);
            const auto &spot=a.spawns[(3*(wave-1))%a.spawnCount];
            mem<float>(0x7098)=spot.x; mem<float>(0x70a0)=spot.z;
            mem<uint16_t>(0x161ae6a)=2;
            survival_advance(0x161ae68);
            mem<uint16_t>(0x161ae6a)=3;
            Spread bonus;
            CHECK(readBook(bonus) && turnPage(Action::take));
            if (bonus.twoLeft()) {
                CHECK(survival_hold() && readBook(bonus));
                if (bonus.rerolls) {
                    auto first=bonus.choices[bonus.claimed];
                    CHECK(turnPage(Action::reroll) && survival_hold() && readBook(bonus));
                    CHECK(bonus.claimed<3 && bonus.selected!=bonus.claimed);
                    CHECK(bonus.choices[bonus.claimed].power==first.power);
                    for (unsigned i=0;i<3;++i)
                        if (i!=bonus.claimed) CHECK(bonus.choices[i].power!=first.power);
                }
                CHECK(turnPage(Action::take));
            }
            CHECK(!survival_hold());
            survival_advance(0x161ae68);
            const unsigned n=mem<uint16_t>(0x165a178), start=mem<uint16_t>(0x5100+6);
            CHECK(n==std::min(a.waveLimit,6+2*(wave-1)));
            CHECK(mem<uint16_t>(0x161ae14)<=35+28*n);
            bool used[survival::maxMarkers]={},models[78]={};
            unsigned guardian=survival::maxMarkers;
            for (unsigned j=0;j<n;++j) {
                const unsigned id=command(start+8*j+4), model=command(start+8*n+12*j+2);
                CHECK(id<a.spawnCount && !used[id] && model<78 && !models[model]);
                used[id]=models[model]=true;
                if (model==10 || model==11) guardian=id;
                const float dx=a.spawns[id].x-spot.x,dz=a.spawns[id].z-spot.z;
                CHECK(dx*dx+dz*dz>=24*24);
                if (stage==1 && (model==8 || model==9 || model==55 || model==56)) {
                    CHECK(dx*dx+dz*dz>=48*48);
                    CHECK(survival::approachLength(stage,a.spawns[id],spot)<=210.f);
                }
            }
            if (stage==1) {
                float longest=0.f;
                for (unsigned j=0;j<a.spawnCount;++j)
                    if (used[j]) longest=std::max(longest,survival::approachLength(stage,a.spawns[j],spot));
                for (unsigned j=0;j<a.spawnCount;++j) {
                    const auto &p=a.spawns[j];
                    if (!used[j] && std::hypot(p.x-spot.x,p.z-spot.z)>=24.f)
                        CHECK(longest<=std::max(210.f,survival::approachLength(stage,p,spot)));
                }
            }
            if (guardian!=survival::maxMarkers) {
                auto approach=[&](unsigned id) {
                    const float dx=a.spawns[id].x-spot.x,dz=a.spawns[id].z-spot.z;
                    const float distance=survival::approachLength(stage,a.spawns[id],spot);
                    return dx*dx+dz*dz<48.f*48.f ? 1.e9f : std::abs(distance-65.f);
                };
                for (unsigned j=0;j<a.spawnCount;++j)
                    if (used[j]) CHECK(approach(guardian)<=approach(j));
            }
        }
        survival_leave();
    }
    CHECK(fs::remove(dir/L"Deadite-Survival.ini"));
    CHECK(fs::remove(dir));
    return 0;
}

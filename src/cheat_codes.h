#pragma once

enum CodeSound { CODE_SILENT, CODE_CURSOR, CODE_LETTER, CODE_ACCEPT, CODE_ACTIVATE, CODE_BACK };
#ifdef __cplusplus
extern "C"
#endif
enum CodeSound recomp_take_code_sound(void);

// The stock invulnerability and ammunition hooks consume 4 and 32.
// All other switches are host-only. Never copy this mask into guest flags.
enum CheatFlag {
    CHEAT_AMMO=32, CHEAT_FUEL=256, CHEAT_HEALTH=4, CHEAT_HEADS=512,
    CHEAT_BLOOD=1024, CHEAT_MAGIC=2048, CHEAT_RIPCORD=4096, CHEAT_LETHAL=8192,
    CHEAT_SPEED=16384, CHEAT_HORDE=32768, CHEAT_VISUAL=CHEAT_HEADS|CHEAT_BLOOD
};
static inline int cheat_gameplay(unsigned mask) {return (mask & ~CHEAT_VISUAL)!=0;}
// Weapon IDs are for the firing hand, never the weapon in Ash's other hand.
static inline int cheat_free_ammo(unsigned mask,unsigned weapon) {
    return weapon==23 || weapon==24 ? (mask&CHEAT_FUEL)!=0 : (mask&CHEAT_AMMO)!=0;
}
static inline int cheat_saw_hit(unsigned type) {
    return (type>=4 && type<=6) || type==10 || (type>=45 && type<=52) || type==56 || type==57;
}
static inline int cheat_player_hit(unsigned mask,unsigned type,int damage,int health) {
    if (damage<=0 || health<=0) return damage;
    if (mask&CHEAT_LETHAL) return health;
    if ((mask&CHEAT_RIPCORD) && cheat_saw_hit(type)) return damage>16383?32767:2*damage;
    return damage;
}

#ifdef __cplusplus
// Modify the local shader input, never the shared vertex buffer or collision
// skeleton. The signed palette indices are three constant rows per joint.
inline void cheat_head_vertex(float v[][4]) {
    float *p=v[0];
    if (p[1]<4.f || p[0]<-3.f || p[0]>3.f) return;
    float weight=0.f,neck=0.f,center=0.f;
    for (unsigned i=0;i<3;++i) {
        const float joint=v[1][i];
        if ((joint==-81 || joint==-78) && p[1]>9.4f && p[1]<13.f && p[2]>-1.9f && p[2]<2.f) {
            neck=10.12f;center=.25f; // Ash, including facial animation
        } else if ((joint==-57 || joint==-54) && p[1]>8.f && p[1]<15.f && p[2]>-2.3f && p[2]<4.f) {
            neck=9.9f;center=0.f; // townspeople, Deadites and heavy rigs
        } else if (joint>=-75 && joint<=-60 && p[1]<7.5f && p[2]>2.1f && p[2]<5.2f) {
            neck=5.5f;center=2.55f; // hound skull, lower jaw and ears
        } else continue;
        weight+=v[2][2-i]; // The vertex program unpacks normalized BGRA in reverse order.
    }
    if (weight<=0.f) return;
    const float scale=.82f*(weight>1.f?1.f:weight);
    p[0]+=scale*p[0];p[1]+=scale*(p[1]-neck);p[2]+=scale*(p[2]-center);
}
#endif

#ifdef __cplusplus
#include <cstring>
#include <string>
namespace codes {
struct Tip { const char *word; const wchar_t *title, *effect; unsigned flag; };
constexpr Tip tips[]={
    {"BUCKSHOT",L"This Is My Boomstick!",L"Unlimited ammo except fuel.",CHEAT_AMMO},
    {"FILLERUP",L"Groovy",L"Endless Spray Pump and Flamethrower fuel.",CHEAT_FUEL},
    {"THEKING",L"The Chosen One",L"Ash is invincible.",CHEAT_HEALTH},
    {"BIGCHIN",L"Big Head Mode",L"Everybody gets a big head.",CHEAT_HEADS},
    {"SPLAT",L"Bloodbath",L"Extra blood with every hit.",CHEAT_BLOOD},
    {"NIKTO",L"Necronomicon Unleashed",L"Unlimited spell energy.",CHEAT_MAGIC},
    {"RIPCORD",L"Chainsaw Massacre",L"The chainsaw does more damage.",CHEAT_RIPCORD},
    {"BYEBYE",L"One Hit Wonder",L"One hit kills any enemy.",CHEAT_LETHAL},
    {"DELTA",L"Turbo Ash",L"Ash moves faster.",CHEAT_SPEED},
    {"JOINUS",L"Deadite Invasion",L"Bigger Deadite Survival waves.",CHEAT_HORDE}
};
constexpr int count=sizeof(tips)/sizeof(tips[0]);
constexpr unsigned valid=(1u<<count)-1;
enum class View { list, magazine, entry };
struct Menu {
    View view=View::list, prior=View::list;
    unsigned known=0, active=0;
    int row=-1, tip=0, slip=-1, key=0;
    std::string word;
    const wchar_t *message=nullptr;
    bool bad=false, typing=false;
    bool unlocked(int i) const {return i>=0 && i<count && (known&(1u<<i));}
    bool on(int i) const {return unlocked(i) && (active&tips[i].flag);}
    int lines() const {
        int n=1;
        for (int i=0;i<count;++i) if (unlocked(i)) ++n;
        return n;
    }
    CodeSound move(int dx,int dy) {
        if (view==View::magazine) {tip=(tip+count+(dx?5:dy))%count;return CODE_CURSOR;}
        if (view==View::list) {
            message=nullptr;
            const int last=row;
            if (dy) do {row=(row+1+dy+count+1)%(count+1)-1;} while(row>=0 && !unlocked(row));
            if (dx && unlocked(row) && on(row)==(dx<0)) return accept();
            return row!=last ? CODE_CURSOR : CODE_SILENT;
        }
        typing=false;
        if (key==27) key=dy<0?22:4;
        else if (dx) key=key/9*9+(key%9+9+dx)%9;
        else {key+=dy*9;if(key<0 || key>=27) key=27;}
        return CODE_CURSOR;
    }
    bool back() {
        message=nullptr;
        if (view==View::list) return false;
        if (view==View::magazine) view=prior;
        else {view=View::list;row=-1;}
        return true;
    }
    void read() {
        if(view==View::magazine) {back();return;}
        prior=view;
        if(view==View::list && row>=0) tip=row;
        view=View::magazine;
    }
    void resetWord() {word.clear();key=0;bad=typing=false;slip=-1;}
    CodeSound type(char c,bool direct=true) {
        if (view==View::magazine || c<'A' || c>'Z') return CODE_SILENT;
        if (view==View::list) {resetWord();view=View::entry;}
        if (bad) word.clear();
        typing=direct;bad=false;
        if (word.size()>=8) return CODE_SILENT;
        word+=c;
        return CODE_LETTER;
    }
    CodeSound erase() {
        if (view!=View::entry) return CODE_SILENT;
        bad=false;
        if (word.empty()) return CODE_SILENT;
        word.pop_back();
        return CODE_BACK;
    }
    CodeSound submit() {
        if (view!=View::entry) return CODE_SILENT;
        const bool almost=word=="NECKTIE";
        for (int i=0;i<count;++i) if(word==tips[i].word || (almost && i==5)) {
            message=almost?L"Close enough.":unlocked(i)?L"You already know this one.":L"Code accepted!";
            known|=1u<<i;row=tip=i;resetWord();view=View::list;
            return CODE_ACCEPT;
        }
        bad=true;
        return CODE_BACK;
    }
    CodeSound accept() {
        message=nullptr;
        if(view==View::magazine) {
            if(unlocked(tip)) {row=tip;view=View::list;}
            else {
                if(slip!=tip) resetWord();
                slip=tip;view=View::entry;
            }
            return CODE_SILENT; // The magazine plays its page flip.
        }
        if(view==View::list) {
            if(row<0) {view=View::entry;return CODE_ACCEPT;}
            if(!unlocked(row)) return CODE_SILENT;
            active^=tips[row].flag;
            return on(row) ? CODE_ACTIVATE : CODE_BACK;
        }
        if (key==27) return submit();
        if (key==26) return erase();
        return type(char('A'+key),false);
    }
};
}
#endif

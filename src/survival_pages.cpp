#include "survival_pages.h"
#include <algorithm>
#include <cstddef>
#include <iterator>

extern "C" ptrdiff_t xbox_GetMemoryOffset(void);

namespace survival {
unsigned PageInput::present(uint64_t nowMs) {
    if (!started) { started=true; start=nowMs; }
    const unsigned elapsed=unsigned(std::min<uint64_t>(leadMs+fadeMs,nowMs-start));
    shown=elapsed==leadMs+fadeMs;
    if (shown && !armed && (held&(take|reroll))) waiting=true;
    return elapsed;
}

unsigned PageInput::poll(uint64_t nowMs,unsigned buttons) {
    const unsigned edge=buttons&~held;
    held=buttons;
    if (armed) return edge;

    // Drop combat taps instead of queuing them. Every new attack restarts
    // the quiet period, even if the player keeps tapping past the fade.
    if (buttons&(take|reroll)) {
        released=false;
        if (shown) waiting=true;
    } else {
        if (!released) { released=true; releasedAt=nowMs; }
        if (shown && nowMs-releasedAt>=releaseMs) {
            armed=true;
            waiting=false;
        }
    }
    return 0;
}

namespace {
using P=Power;
using G=Grade;
using S=Sign;
constexpr Page pages[]={
    {L"Boomstick, Baby!","Shotgun blasts deal 15% more damage.",G::common,S::gun,6},
    {L"Groovy","Your chainsaw deals 20% more damage.",G::common,S::saw,6},
    {L"Shop Smart","Adds a weapon to your inventory. Guns come loaded with spare ammo.",G::common,S::sword,0},
    {L"Buckshot Buffet","Get 12 shrapnel shells. Switch ammo on your shotgun to use them.",G::common,S::shells,0},
    {L"Deadite Insurance","Gain one extra health gem and fill it immediately.",G::rare,S::health,4},
    {L"Knowby's Apprentice","Learn this spell and refill your magic.",G::common,S::spell,0},
    {L"Soul Survivor","Recover 4 magic for each Deadite killed.",G::rare,S::mana,3},
    {L"Bloodbath","Each chainsaw kill has a 35% chance to restore half a health gem.",G::rare,S::saw,1},
    {L"Double Trouble","Replace your shotgun with the eight-shot drum model. Get 24 extra shells.",G::legendary,S::drum,1},
    {L"Hail to the King","Survive one fatal blow with two health gems and 3 seconds of protection.",G::legendary,S::crown,1},
    {L"Demonic Pact","Deal double spell damage. Lose a quarter of your maximum health.",G::cursed,S::spell,1},
    {L"Trigger Happy","Fire and reload your shotgun twice as fast. Each blast spends an extra shell if you have one.",G::cursed,S::shot,1},
    {L"Blood Money","Each kill heals 25 health. Health pickups stop working.",G::cursed,S::health,1},
    {L"Mind Over Matter","Raise your magic limit by 25 and refill your magic.",G::common,S::mana,4},
    {L"Diamond Edge","Fit a diamond blade to your chainsaw. Keep all your saw damage upgrades.",G::legendary,S::saw,1},
    {L"Thick Skin","Take 8% less damage from enemy attacks.",G::rare,S::health,5},
    {L"Fire Sale","Get 12 explosive shells and 16 standard shells.",G::rare,S::fire,0},
    {L"Patch Job","Recover up to two health gems and get 12 shells.",G::common,S::health,0},
    {L"Stockroom Key","Restock every gun you own. Get explosive and shrapnel shells and refill magic.",G::legendary,S::drum,0},
    {L"Last Laugh","Deal 10% more damage with every weapon and damaging spell.",G::rare,S::shot,5},
    {L"Box of Shells","Add 36 standard shotgun shells to your supply.",G::common,S::shells,0}
};
static_assert(std::size(pages)==unsigned(P::count));
struct Grant { unsigned id, pool, rounds; const wchar_t *name; };
constexpr Grant guns[]={
    {13,4,48,L"Pistol"}, {9,0,0,L"Sword"}, {18,11,18,L"Hand cannon"},
    {25,7,120,L"Gatling gun"}, {24,16,100,L"Flamethrower"}, {2,0,0,L"Shovel"}
};
// Story locks, summons and possession can require actors a Survival map never loads.
constexpr Grant spells[]={
    {0,0,0,L"Stun"}, {1,0,0,L"Extra Strength"}, {3,0,0,L"Seismic Wave"},
    {4,0,0,L"Rain of Fire"}, {10,0,0,L"Lightning"}
};
template<class T> T &at(unsigned address) { return *reinterpret_cast<T *>(xbox_GetMemoryOffset()+address); }
unsigned actor() { return at<unsigned>(0x1619bdc); }
unsigned player() { return at<unsigned>(0x1619bd8); }
int16_t &hp() { return at<int16_t>(actor()+0x110); }
int16_t &maxHp() { return at<int16_t>(player()+0xfc); }
float &mana() { return at<float>(0x16041c0); }
float &maxMana() { return at<float>(0x16041c4); }
unsigned &owned(unsigned id) { return at<unsigned>(0x1603dc0+4*id); }
int16_t &variant(unsigned id) { return at<int16_t>(0x1603e54+16*id); }
unsigned &weapon(unsigned slot) { return at<unsigned>(0x16040a4+4*slot); }
unsigned &learned(unsigned id) { return at<unsigned>(0x16041e4+4*id); }
unsigned &enabled(unsigned pool) { return at<unsigned>(0x163600+16*pool); }
int16_t &reserve(unsigned pool) { return at<int16_t>(0x163604+16*pool); }
int16_t &clip(unsigned pool) { return at<int16_t>(0x163606+16*pool); }
void supply(unsigned pool,unsigned rounds,unsigned gun) {
    if (!pool) return;
    unsigned capacity=std::min(999u,at<unsigned>(0x162aa4+80*gun));
    int total=std::min(9999,std::max(0,int(reserve(pool))+clip(pool)+int(rounds)));
    enabled(pool)=1;
    clip(pool)=int16_t(std::min(int(capacity),total));
    reserve(pool)=int16_t(total-clip(pool));
}
void replace(unsigned base,unsigned upgrade) {
    owned(upgrade)=1;
    variant(upgrade)=variant(base);
    owned(base)=0;
    for (unsigned i=0;i<3;++i) if (weapon(i)==base) weapon(i)=upgrade;
}
unsigned pick(Book &book,bool magic) {
    unsigned chosen=~0u,n=0;
    auto take=[&](const Grant &g){
        if ((magic?learned(g.id):owned(g.id))!=1 && book.random(++n)==0) chosen=g.id;
    };
    if (magic) for (auto &g:spells) take(g);
    else for (auto &g:guns) take(g);
    return chosen;
}
}
const Page &page(Power id) { return pages[unsigned(id)]; }
const wchar_t *itemName(Choice c) {
    if (c.power==P::shop) for (auto &g:guns) if (g.id==c.item) return g.name;
    if (c.power==P::apprentice) for (auto &s:spells) if (s.id==c.item) return s.name;
    return L"";
}
unsigned Book::random(unsigned bound) {
    rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
    return unsigned((uint64_t(rng)*bound)>>32);
}
void Book::vitals(Spread &v) const {
    if (actor() && player()) {
        v.health=std::max(0,int(hp())); v.capacity=std::max(0,int(maxHp()));
        v.magic=unsigned(std::max(0.f,mana())); v.maxMagic=unsigned(std::max(0.f,maxMana()));
    }
}
void Book::deal(Spread &v,const Spread *old) {
    v.selected=0;
    v.rerolls=spent<rerollsPerRun ? rerollsPerRun-spent : 0;
    vitals(v);
    if (old) v.claimed=old->claimed;
    const unsigned slots=v.claimed<3 ? 2 : 3;
    const auto gun=pick(*this,false),spell=pick(*this,true);
    const bool caster=learned(3)==1 || learned(4)==1 || learned(10)==1;
    bool curse=false;
    // Deal the milestone first, then shuffle its position. Supplies keep all
    // three slots useful even in an endless run with every rank filled.
    for (unsigned slot=0;slot<slots;++slot) {
        const bool milestone=slots==3 && !slot && v.wave%5==0;
        const Grade required=v.wave%10==0 ? G::legendary : G::rare;
        unsigned weight=0;
        for (unsigned pass=0;pass<2 && !weight;++pass) {
            for (unsigned i=0;i<std::size(pages);++i) {
                auto id=P(i);
                const auto &card=page(id);
                const auto grade=card.grade;
                if (milestone && grade!=required) continue;
                if (card.limit && rank(id)>=card.limit) continue;
                if (grade==G::legendary && v.wave<5) continue;
                if (grade==G::cursed && (curse || v.wave<2)) continue;
                if ((id==P::shop && gun==~0u) || (id==P::apprentice && spell==~0u) ||
                    (id==P::pact && !caster) || (id==P::insurance && v.capacity>=1600) ||
                    (id==P::focus && v.maxMagic>=200) ||
                    (id==P::firstAid && v.health>=v.capacity) ||
                    (id==P::drum && owned(17)==1) || (id==P::steel && owned(7)==1)) continue;
                auto same=[id](const Choice &c){return c.power==id;};
                if (std::any_of(v.choices.begin(),v.choices.begin()+slot,same)) continue;
                if (old && slots==2 && same(old->choices[v.claimed])) continue;
                if (old && !pass && std::any_of(old->choices.begin(),old->choices.end(),same)) continue;
                unsigned w=grade==G::legendary ? 2 : grade==G::rare ? 7 : grade==G::cursed ? 5 : 12;
                if (id==P::shop || id==P::apprentice) w+=8;
                weight+=w;
                if (random(weight)<w)
                    v.choices[slot]={id,id==P::shop ? gun : id==P::apprentice ? spell : 0,rank(id)+1};
            }
        }
        curse|=page(v.choices[slot].power).grade==G::cursed;
    }
    for (unsigned n=slots;n>1;--n) std::swap(v.choices[n-1],v.choices[random(n)]);
    if (slots==2) {
        v.choices[2]=old->choices[v.claimed];
        std::swap(v.choices[2],v.choices[v.claimed]);
        if (v.selected==v.claimed) v.move(1);
    }
}

void Book::remember() {
    auto &s=initial;
    s.actor=actor(); s.player=player();
    s.hp=hp(); s.maxHp=maxHp(); s.mana=mana(); s.maxMana=maxMana();
    for (unsigned i=0;i<3;++i) s.active[i]=weapon(i);
    for (unsigned i=0;i<12;++i) s.spells[i]=learned(i);
    for (unsigned i=1;i<18;++i) s.ammo[i]={enabled(i),reserve(i),clip(i)};
    for (unsigned i=1;i<27;++i) s.gear[i]={owned(i),variant(i)};
}
void Book::restore() {
    const auto &s=initial;
    if (s.actor) {
        if (s.player && player()==s.player && actor()==s.actor && at<unsigned>(0x16d5d0)==1) {
            maxHp()=s.maxHp;
            // Don't undo the death animation on the way to the results screen.
            if (hp()>0) hp()=s.hp;
        }
        mana()=s.mana; maxMana()=s.maxMana;
        for (unsigned i=0;i<3;++i) weapon(i)=s.active[i];
        for (unsigned i=0;i<12;++i) learned(i)=s.spells[i];
        for (unsigned i=1;i<18;++i) {
            enabled(i)=s.ammo[i].enabled; reserve(i)=s.ammo[i].spare; clip(i)=s.ammo[i].clip;
        }
        for (unsigned i=1;i<27;++i) { owned(i)=s.gear[i].enabled; variant(i)=s.gear[i].type; }
        at<unsigned>(0x16388ac)=1;
    }
    *this=Book{};
}
void Book::heal(unsigned amount) {
    if (actor() && player() && hp()>0 && maxHp()>0)
        hp()=int16_t(std::min(int(maxHp()),int(hp())+int(amount)));
}
void Book::apply(Choice c) {
    if (!actor() || !player() || hp()<=0) return;
    if (!initial.actor) remember();
    const auto power=c.power;
    if (page(power).limit) ++ranks[unsigned(power)];
    const auto shotgun=owned(17)==1 ? 17u : 15u;
    switch (power) {
    case P::apprentice: learned(c.item)=1; mana()=maxMana(); break;
    case P::shop:
        for (auto &g:guns) if (g.id==c.item) {
            owned(g.id)=1;
            variant(g.id)=0;
            supply(g.pool,g.rounds,g.id);
        }
        break;
    case P::buckshot: supply(2,12,shotgun); break;
    case P::insurance: maxHp()=int16_t(std::min(1600,maxHp()+200)); heal(200); break;
    case P::focus: maxMana()=std::min(200.f,maxMana()+25); mana()=maxMana(); break;
    case P::drum: replace(15,17); supply(1,24,17); break;
    case P::steel: replace(4,7); break;
    case P::pact:
        maxHp()=int16_t(maxHp()*3/4);
        hp()=std::min(hp(),maxHp());
        break;
    case P::fire: supply(3,12,shotgun); supply(1,16,shotgun); break;
    case P::firstAid: heal(400); supply(1,12,shotgun); break;
    case P::hoard:
        supply(1,48,shotgun); supply(2,16,shotgun); supply(3,16,shotgun);
        for (auto &g:guns) if (owned(g.id)==1) supply(g.pool,g.rounds,g.id);
        mana()=maxMana();
        break;
    case P::ammo: supply(1,36,shotgun); break;
    default: break; // Passive effects read their rank from this run.
    }
    at<unsigned>(0x16388ac)=1;
}
void Book::harvest(unsigned total) {
    if (total<=harvested) return;
    const unsigned count=total-harvested;
    harvested=total;
    if (rank(P::survivor)) mana()=std::min(maxMana(),mana()+4.f*rank(P::survivor)*count);
    if (rank(P::bloodMoney)) heal(25*count);
}
int Book::defend(int damage) {
    if (grace>0) return 0;
    damage=std::max(1,(damage*(100-8*int(rank(P::buck)))+50)/100);
    if (rank(P::king) && !savedOnce && actor() && hp()>0 && damage>=hp()) {
        savedOnce=true;
        grace=90;
        hp()=int16_t(std::min(400,int(maxHp())));
        return 0;
    }
    return damage;
}
int Book::strike(unsigned attack,int damage,unsigned target,unsigned source) {
    if (damage<=0 || !target || target==actor()) return damage;
    // Damage types in the native 44-byte hit table. One shot can land
    // several pellets, and the last one can have a different damage type.
    const bool magic=attack==17 || attack==19 || attack==33;
    if (source!=actor() && !magic) return damage;
    const bool saw=(attack>=4 && attack<=6) || attack==10 || (attack>=45 && attack<=52);
    const bool shells=attack==0 || attack==2 || attack==3 || attack==38 || attack==39 || attack==56;
    unsigned percent=100+10*rank(P::vengeance);
    if (saw) percent+=20*rank(P::groovy);
    if (shells) percent+=15*rank(P::boomstick);
    if (magic && rank(P::pact)) percent*=2;
    int hit=std::min(32767,(damage*int(percent)+50)/100);
    if (saw && rank(P::bloodbath)) {
        const int left=at<int16_t>(target+0x110);
        if (left>0 && hit>=left && random(100)<35) heal(100);
    }
    return hit;
}
}

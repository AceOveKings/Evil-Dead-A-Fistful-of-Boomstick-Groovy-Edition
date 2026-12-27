#pragma once
#include <array>
#include <cstdint>

namespace survival {
struct Counters {
    unsigned seconds=0,kills=0,wave=0;
    unsigned speedAlpha=0,ammoAlpha=0,strengthAlpha=0; // 0..256, fades over the last second
};
Counters counters();

enum class Grade { common, rare, legendary, cursed };
enum class Sign { gun, saw, health, mana, spell, shells, drum, fire, crown, shot, sword };
enum class Power {
    boomstick, groovy, shop, buckshot, insurance, apprentice, survivor, bloodbath, drum, king,
    pact, trigger, bloodMoney, focus, steel, buck, fire, firstAid, hoard, vengeance, ammo,
    sharpen, motor, blade, electric, spade, barrel, siphon, torch,
    pistolAmmo, gatlingAmmo, grape, launcherAmmo, count
};
struct Page {
    const wchar_t *title;
    const char *text;
    Grade grade;
    Sign sign;
    unsigned limit; // Zero means a supply grant that can be drawn again.
};
const Page &page(Power power);
struct Choice {
    Power power{};
    unsigned item=0, level=0;
};
const wchar_t *itemName(Choice choice);
struct Spread {
    std::array<Choice,3> choices{};
    unsigned wave=0,kills=0,rerolls=0,selected=0;
    unsigned milestone=0,claimed=3; // index of the first pick, or no page taken
    bool twoLeft() const { return milestone && claimed==choices.size(); }
    void move(unsigned step) {
        do selected=(selected+step)%3; while (selected==claimed);
    }
    unsigned health=0,capacity=0,magic=0,maxMagic=0;
    uint64_t edition=0;
};
enum class Action { previous, next, reroll, take };
bool readBook(Spread &snapshot);
bool turnPage(Action action);

// Presentation and input share this state under the menu lock. Wall time
// keeps the transition independent of the frozen simulation and frame rate.
struct PageInput {
    enum : unsigned { leadMs=900, fadeMs=300, releaseMs=350,
                      previous=1, next=2, take=4, reroll=8 };
    unsigned held=0;
    bool waiting=false;

    unsigned present(uint64_t nowMs);
    unsigned poll(uint64_t nowMs,unsigned buttons);
    void waitForRelease() { armed=released=false; }
private:
    uint64_t start=0, releasedAt=0;
    bool started=false, shown=false, released=false, armed=false;
};

struct Loot { unsigned item, quantity; };
struct Book {
    // Nothing in this object is a profile setting or a save-game field.
    std::array<unsigned,unsigned(Power::count)> ranks{};
    static constexpr unsigned rerollsPerRun=3;
    unsigned rng=1, spent=0, harvested=0;
    bool savedOnce=false;
    float grace=0;
    unsigned rank(Power id) const { return ranks[unsigned(id)]; }
    unsigned random(unsigned bound);
    Loot rollDrop(unsigned previous);
    void vitals(Spread &view) const;
    void deal(Spread &view, const Spread *previous);
    void apply(Choice choice);
    void harvest(unsigned total);
    void heal(unsigned amount);
    void restore();
    int defend(int damage);
    int strike(unsigned attack,int damage,unsigned target,unsigned source);
private:
    // Stash the native fields we can change, before the very first selection.
    struct Ammo { unsigned enabled; int16_t spare,clip; };
    struct Weapon { unsigned enabled; int16_t type; };
    struct Loadout {
        unsigned actor=0,player=0;
        int16_t hp=0, maxHp=0;
        float mana=0, maxMana=0;
        unsigned active[3]{},spells[12]{};
        Ammo ammo[18]{};
        Weapon gear[27]{};
    } initial;
    void remember();
};
}

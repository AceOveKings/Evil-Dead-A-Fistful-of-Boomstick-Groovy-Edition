#include "achievements.h"
#include "story_progress.h"
#include <cstdio>

static bool museum, plus, storyClear;
extern "C" int story_plus_available() { return storyClear; }
extern "C" int boss_rush_clear(unsigned) { return 0; }
extern "C" int story_museum_active() { return museum; }
extern "C" int story_campaign_finished() { return plus; }
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Line %d failed: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    using namespace achievements;
    achievements_init(nullptr); // Memory only. Never write the player's profile.
    const auto initial=unlocked();
    constexpr unsigned bonus=76; // Existing one-based save ID 77.
    for (unsigned i=0;i<count;++i) CHECK(entry(i).hidden==(i==bonus));
    CHECK(entry(bonus).title==L"???" && entry(bonus).description==L"Take a trip to Crystal Lake.");
    CHECK(!costumeProgress().storyCleared && !costumeProgress().available.test(ASH_CRYSTAL_LAKE));
    achievements_mark_assisted();
    achievements_campaign_clear("BOSS1.BIN");
    achievements_arcade_clear(0,0,1000,1);
    achievements_crystal_lake_clear();
    achievements_boss_rush_clear(1,1);
    achievements_survival(1000,3600);
    CHECK(achievements_assisted() && initial==unlocked());
    achievements_level_begin();
    CHECK(!achievements_assisted());
    auto owned = [] { return costumeProgress().available; };
    CHECK(owned().count() == 1 && owned().test(ASH_ORIGINAL));
    museum = true;
    achievements_campaign_clear("BOSS1.BIN");
    CHECK(owned().count() == 1);
    museum = false;
    achievements_campaign_clear("BOSS1.BIN");
    CHECK(owned().test(ASH_MEDIEVAL));
    achievements_campaign_clear("BOSS2.BIN");
    CHECK(owned().test(ASH_DOOM));
    achievements_campaign_clear("BOSS3.BIN");
    CHECK(owned().test(ASH_ASHLEY_K) && !owned().test(ASH_ROYAL) && !crownRevealPending());
    storyClear=true;
    CHECK(costumeProgress().storyCleared && !owned().test(ASH_CRYSTAL_LAKE));
    CHECK(!entry(bonus).hidden && entry(bonus).title==L"Face Off at Crystal Lake");
    CHECK(entry(bonus).description==L"Take a trip to Crystal Lake." && !unlocked().test(bonus));
    achievements_arcade_clear(3,1,10,20);
    CHECK(!owned().test(ASH_THE_KING));
    achievements_arcade_clear(3,1,21,20);
    CHECK(owned().test(ASH_THE_KING));
    for (int i=0;i<4;++i) achievements_arcade_clear(5,i,1,5);
    CHECK(!owned().test(ASH_DEADITE) && !owned().test(ASH_ELM_STREET));
    achievements_arcade_clear(5,4,1,5);
    CHECK(owned().test(ASH_DEADITE) && !owned().test(ASH_ELM_STREET));
    CHECK(!owned().test(ASH_PRESIDENTIAL));
    for (int i=0;i<6;++i) achievements_arcade_clear(i,0,1,5);
    CHECK(owned().test(ASH_PRESIDENTIAL));
    uint32_t items[32]{};
    achievements_sample("EDMAP5.BIN",1500,1600,0,items,items);
    CHECK(owned().test(ASH_S_MART) && !owned().test(ASH_CRYSTAL_LAKE));
    achievements_crystal_lake_clear();
    CHECK(owned().test(ASH_CRYSTAL_LAKE) && !owned().test(ASH_ROYAL));
    CHECK(unlocked().test(bonus) && !entry(bonus).hidden);
    plus = true;
    achievements_campaign_clear("BOSS3.BIN");
    CHECK(owned().test(ASH_ROYAL) && crownRevealPending());
    CHECK(!owned().test(ASH_ELM_STREET));
    CHECK(!unlocked()[77] && !unlocked()[78] && !unlocked()[79]);
    achievements_boss_rush_clear(60000,0);
    CHECK(unlocked()[77] && !unlocked()[78] && !unlocked()[79]);
    CHECK(owned().test(ASH_ELM_STREET) && owned().all());
    achievements_boss_rush_clear(59999,0);
    CHECK(unlocked()[78] && !unlocked()[79]);
    achievements_boss_rush_clear(65000,1);
    CHECK(unlocked()[79] && owned().all());
    const auto beforeSurvival=unlocked();
    achievements_survival(24,299);
    CHECK(unlocked()==beforeSurvival);
    achievements_survival(25,300);
    CHECK(unlocked()[80] && unlocked()[83] && unlocked().count()==beforeSurvival.count()+2);
    achievements_survival(99,599);
    CHECK(!unlocked()[81] && !unlocked()[84]);
    achievements_survival(100,600);
    CHECK(unlocked()[81] && unlocked()[84] && !unlocked()[82] && !unlocked()[85]);
    achievements_survival(249,899);
    CHECK(!unlocked()[82] && !unlocked()[85]);
    achievements_survival(250,900);
    CHECK(unlocked()[82] && unlocked()[85] && unlocked().count()==beforeSurvival.count()+6);
    CHECK(owned().all());
    finishCrownReveal();
    achievements_campaign_clear("BOSS3.BIN");
    CHECK(!crownRevealPending());
}

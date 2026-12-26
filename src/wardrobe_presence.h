#pragma once
#include <algorithm>
#include <array>
#include <cstring>

namespace wardrobe {
using Point = std::array<float,3>;

// Authored walkable floors belong to maps. A checkpoint (including one in
// the middle of an encounter) only changes the player's distance from it.
inline const Point *entrance(const char *path) {
    static constexpr Point floors[] = {
        {1371.11f,19.f,281.96f}, {796.78f,42.23f,1407.79f}, {1190.17f,48.f,1301.69f},
        {676.87f,38.23f,1006.44f}, {2895.54f,53.10f,1504.59f}, {1817.64f,26.98f,1620.52f}
    };
    constexpr char prefix[]="MAPS\\BINXMF\\EDMAP";
    if (!path || _strnicmp(path,prefix,sizeof(prefix)-1)) return nullptr;
    const unsigned index=unsigned(path[sizeof(prefix)-1]-'1');
    return index<sizeof(floors)/sizeof(*floors) && !_stricmp(path+sizeof(prefix),".BIN")
        ? &floors[index] : nullptr;
}

struct Presence {
    bool nearby=false;
    float progress=0;

    // Separate entry and exit radii keep a player straddling the boundary
    // from repeatedly starting the effect. Reverse in place on a quick turn.
    void advance(float distanceSquared,float height,float seconds) {
        const float radius=nearby ? 192.f : 180.f;
        nearby=distanceSquared<radius*radius && height<(nearby ? 80.f : 72.f);
        progress=std::max(0.f,std::min(1.f,progress+seconds*(nearby ? 1.f/.68f : -1.f/.56f)));
    }
    float openness() const {
        return progress*progress*(3.f-2.f*progress);
    }
};
}

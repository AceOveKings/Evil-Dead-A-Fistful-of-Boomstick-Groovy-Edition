#pragma once
#include <cstdint>

namespace survival {
struct Point { float x,y,z; };
struct Gate {
    unsigned collider;
    float x,z,x2,z2, ground, height;
};
constexpr unsigned maxEnemies=24, maxMarkers=30;
// Keep route data past the largest Survival mission, aligned to 4 bytes.
constexpr unsigned routeOffsetWords=1024;
struct Arena {
    unsigned colliderCount;
    const Gate *gates;
    unsigned count;
    Point start{};
    const Point *spawns=nullptr;
    unsigned spawnCount=0, waveLimit=0;
};
const Arena &arena(unsigned stage);
bool prepareArena(unsigned stage, uint32_t world);
float approachLength(unsigned stage,Point from,Point to);
const Arena *activeArena();
float elapsed();
}

#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "map_plan.h"

enum class MapSymbol { ammo, token, door };
void drawMapSymbol(uint32_t *pixels,int stride,int x,int y,int size,MapSymbol kind);

class GameMap {
    struct Point {float x, z;};
    struct Road {Point a,b;};
    MapPlan plan;
    std::vector<Road> roads, walls;
    float paperScale(int w,int h) const;
    struct Landmark {Point world; const wchar_t *label; bool right;};
    std::vector<Landmark> landmarks;
    void loadLandmarks(const char *path);
    struct Mark {Point where; MapSymbol kind;};
    std::vector<Mark> marks;
    void sampleMarkers(const char *path);
    uint64_t nextSample=0;
    void loadWalls(const char *path);
    Point player{}, heading{0.f,1.f}, low{}, high{};
    std::wstring name;
    const wchar_t *marginNote=L"";
    uint64_t retryAt=0;
    bool located=false;
public:
    struct Annotation {float x,y;const wchar_t *label;bool right;};
    std::vector<Annotation> annotations(int w,int h) const;
    void reset();
    void update(const char *path,float x,float z,float lookX,float lookZ);
    bool ready() const {return located;}
    const wchar_t *title() const {return name.c_str();}
    const wchar_t *scribble() const {return marginNote;}
    void draw(uint32_t *pixels,int stride,int x,int y,int width,int height,bool local,
              const std::function<void()> &drawLandmarks={}) const;
};

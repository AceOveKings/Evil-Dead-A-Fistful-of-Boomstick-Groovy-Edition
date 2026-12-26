#pragma once
#include <cstdint>
#include <vector>

class MapPlan {
    int width=0,height=0;
    float west=0,south=0,unit=1;
    bool streets=false;
    std::vector<uint16_t> tiles;
    std::vector<uint8_t> lanes;
    void traceLanes();
    void triangle(float ax,float az,float bx,float bz,float cx,float cz,uint16_t kind);
public:
    void load(const char *level,float &x0,float &z0,float &x1,float &z1);
    bool hasStreets() const {return streets;}
    void draw(uint32_t *pixels,int stride,int w,int h,int border,float x,float z,float scale,bool notebook) const;
};

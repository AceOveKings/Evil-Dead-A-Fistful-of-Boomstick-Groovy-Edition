#include "museum_visitor.h"
#include "museum_entrance.h"
#include <array>
#include <cstdio>

using Pose=std::array<float,40*12>;
using V=MuseumVisitor::V;
static V point(const Pose &pose,int joint,V p) {
    const float *m=pose.data()+joint*12;
    auto row=[&](int i) { return m[i]*p.x+m[i+1]*p.y+m[i+2]*p.z+m[i+3]; };
    return {row(0),row(4),row(8)};
}
static bool valid(const Pose &pose) {
    for (float f:pose) if (!std::isfinite(f)) return false;
    for (int joint=0;joint<40;++joint) {
        const float *m=pose.data()+joint*12;
        const V x{m[0],m[1],m[2]},y{m[4],m[5],m[6]},z{m[8],m[9],m[10]};
        if (std::abs(x.cross(y).dot(z)-1.f)>.001f) return false;
    }
    // Both sides of a joint must agree even when the feet straddle two steps.
    for (int i:{32,36}) {
        V knee{i==32 ? .94f : -.94f,3.77f,.03f};
        V ankle{i==32 ? 1.31f : -1.34f,i==32 ? .52f : .534f,-.566f};
        if ((point(pose,i,knee)-point(pose,i+1,knee)).length()>.001f ||
            (point(pose,i+1,ankle)-point(pose,i+2,ankle)).length()>.001f) return false;
    }
    return point(pose,34,{1.31f,.52f,-.566f}).x>0 && point(pose,38,{-1.34f,.534f,-.566f}).x<0;
}
int main() {
    const auto flat=[](float,float) { return 0.f; };
    const auto stair=[](float x,float z) { return std::floor(.16f*(x+z)+.5f); };
    Pose standing{},pose{};
    MuseumVisitor{}.pose(standing.data(),flat);
    if (!valid(standing)) return 1;
    for (int hz:{30,60,120,240}) {
        using namespace museum_entry;
        Opening tour;
        auto shot=Shot::at(0);
        if (shot.edge[0].x || shot.edge[1].x || shot.lobby || shot.exposure) return 10;
        int clicks=0;
        for (int frame=0;tour.active() && frame<4*hz;++frame) {
            clicks+=tour.advance(1.f/hz);
            const auto next=Shot::at(tour.elapsed);
            if (next.lobby<shot.lobby || next.distance>shot.distance || next.exposure<shot.exposure) return 11;
            for (int i=0;i<2;++i) {
                const auto edge=next.edge[i];
                const float arm=edge.x-(i ? width : -width);
                if (std::abs(std::hypot(arm,edge.z)-width)>.001f || edge.z<0.f) return 12;
            }
            shot=next;
        }
        if (tour.active() || clicks!=1 || tour.advance(1.f) || shot.lobby!=1.f ||
            shot.edge[0].z+shot.distance>=0 || shot.edge[1].z+shot.distance>=0) return 13;
        MuseumVisitor body;
        const float dt=1.f/hz;
        float x=0,z=0;
        body.advance(x,z,0,dt);
        for (int i=0;i<4*hz;++i) {
            const float angle=i*dt*1.5707963f;
            x+=40.f*dt*std::sin(angle);
            z-=51.f*dt*std::cos(angle);
            body.advance(x,z,0,dt);
            body.pose(pose.data(),flat);
            if (!valid(pose) || pose==standing) return 2;
            body.pose(pose.data(),stair);
            if (!valid(pose)) return 3;
        }
        for (int i=0;i<hz*2;++i) body.advance(x,z,i*dt,dt);
        body.pose(pose.data(),flat);
        for (unsigned i=0;i<pose.size();++i)
            if (std::abs(standing[i]-pose[i])>.001f) return 4;
    }
    std::puts("Museum visitor gait, foot clearance and stationary turns passed.");
}

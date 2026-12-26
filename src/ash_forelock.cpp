#include "ash_forelock.h"
#include "platform/host_time.h"
#include <cstdint>

namespace {
struct Vertex {
    ash_forelock::Vec point;
    uint8_t skin[12];
    float normal[3], uv[2];
};
static_assert(sizeof(Vertex)==44);
}

extern "C" void recomp_animate_ash_forelock(void *vertices, unsigned count, const float *world,
                                            const float *bones, int paused) {
    using namespace ash_forelock;
    constexpr unsigned n = rings*sides;
    if (count<2*n || !world || !bones) return;
    Vertex *strand = static_cast<Vertex *>(vertices)+count-2*n;
    const Vertex *rest = strand+n;
    if (rest[0].skin[6]!='F' || rest[0].skin[7]!='C' || rest[n-1].skin[11]!=rings-1) return;
    static Spring spring;
    static const Vertex *lastMesh;
    if (lastMesh != strand) {
        spring = {};
        lastMesh = strand;
    }
    spring.update(pose(world,bones+5*12,bones+11*12,bones+30*12),xbox_HostNowNs()*1.e-9,paused!=0);
    for (unsigned ring=1; ring<rings; ++ring) {
        Vec shift = spring.offset(ring);
        for (unsigned i=ring*sides; i<(ring+1)*sides; ++i)
            strand[i].point = rest[i].point+shift;
    }
}

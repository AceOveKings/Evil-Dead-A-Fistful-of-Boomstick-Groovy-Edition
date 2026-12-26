#include "platform/host_time.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace {
struct Vertex {
    float x, y, z;
    unsigned char skin[12];
    float normal[3], uv[2];
};
static_assert(sizeof(Vertex) == 44);
constexpr int columns = 21, rows = 11, grid = columns * rows;
struct Shoulder {
    float x, y, z;
};
Shoulder jointPoint(const float *palette, int joint, float x, float y, float z) {
    const float *m = palette + joint * 12;
    auto coordinate = [&](int i) { return m[i] * x + m[i + 1] * y + m[i + 2] * z + m[i + 3]; };
    return {coordinate(0), coordinate(4), coordinate(8)};
}
struct Motion {
    Vertex *mesh{};
    uint64_t time{};
    float x{}, y{}, z{}, angle{}, phase{}, flare{}, sway{}, effort{}, armSwing{};
    Shoulder left{}, right{}, wrist{};
};
Motion previous;
} // namespace

// Called on the guest render thread before skinning. The unused bind-pose
// grid is part of the costume package, so reloads can never accumulate edits.
extern "C" void recomp_animate_ash_cape(void *vertices, unsigned count, const float *world,
                                        const float *bones, int paused) {
    if (count < 2 * grid || !world || !bones)
        return;
    auto *end = static_cast<Vertex *>(vertices) + count;
    const unsigned char signature[] = {'C', 'A', 'P', 'E', columns, 0, rows, 0};
    if (memcmp(end[-1].skin, signature, sizeof signature))
        return;
    Vertex *cloth = end - 2 * grid;
    const Vertex *rest = cloth + grid;
    uint64_t now = xbox_HostNowNs();
    float dt = static_cast<float>((now - previous.time) * 1.e-9);
    if (previous.mesh == cloth && dt < 0.004f)
        return;
    float x = world[12], y = world[13], z = world[14], angle = std::atan2(world[8], world[10]);
    Shoulder left = jointPoint(bones, 28, -1.2f, 9.55f, -.25f);
    Shoulder right = jointPoint(bones, 8, 1.2f, 9.55f, -.25f);
    Shoulder wrist = jointPoint(bones, 30, -4.1625f, 9.0425f, -.1975f);
    float dx = x - previous.x, dy = y - previous.y, dz = z - previous.z;
    bool reset = previous.mesh != cloth || dt > .25f || std::hypot(dx, dz) > 12.f;
    if (reset)
        previous = {};
    else if (!paused) {
        float speed = std::min(1.f, std::hypot(dx, dz) / (dt * 42.f));
        float turn = std::remainder(angle - previous.angle, 6.2831853f) / dt;
        auto travel = [](Shoulder a, Shoulder b) {
            float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
            return std::sqrt(x * x + y * y + z * z);
        };
        float action =
            std::min(1.f, (travel(left, previous.left) + travel(right, previous.right)) / (dt * 9.f));
        float response = -std::expm1(-dt * 5.f);
        // A moving wrist twists the hem even when Ash attacks from a standstill.
        float armVelocity = ((wrist.z-previous.wrist.z) - (left.z-previous.left.z)) / dt;
        action = std::max(action, std::min(1.f, travel(wrist, previous.wrist)/(dt*17.f)));
        previous.armSwing += response * (std::max(-1.f,std::min(1.f, armVelocity*.19f)) - previous.armSwing);
        previous.flare += response * (2.05f * speed + 0.84f * action +
                                      std::min(.35f, std::abs(dy) / (dt * 60.f)) - previous.flare);
        float side = (dx * world[0] + dz * world[2]) / (dt * 48.f);
        previous.sway +=
            response * (std::max(-1.36f, std::min(1.36f, -turn * .27f - side * .70f)) - previous.sway);
        previous.effort += response * (std::max(speed, action) - previous.effort);
        previous.phase = std::fmod(previous.phase + dt * (2.0f + 5.8f * previous.effort), 6.2831853f);
    }
    previous.mesh = cloth;
    previous.time = now;
    previous.angle = angle;
    previous.x = x;
    previous.y = y;
    previous.z = z;
    previous.left = left;
    previous.right = right;
    previous.wrist = wrist;
    if (paused && !reset)
        return;
    for (int row = 1; row < rows; ++row) {
        float v = float(row) / (rows - 1), free = v * v * (2.f - v);
        for (int col = 0; col < columns; ++col) {
            int i = row * columns + col;
            float side = 2.f * col / (columns - 1) - 1.f;
            float wave = std::sin(previous.phase - 3.6f * v + 2.2f * side);
            float fold = std::sin(2.f * previous.phase - 4.8f * v - 2.9f * side);
            float flutter = (.025f + .42f * previous.effort) * wave;
            float trail =
                previous.flare + (flutter + .14f * previous.effort * fold) * (.65f + .35f * side * side);
            cloth[i].x = rest[i].x + free * (previous.sway + .86f * flutter + .58f * previous.armSwing);
            cloth[i].z = rest[i].z - free * trail;
            cloth[i].y =
                rest[i].y + free * (.145f * trail * trail + .13f * std::abs(previous.sway) + .13f * flutter);
        }
    }
    // Re-light the folds using the deformed grid. The stitched row keeps its
    // original position and normal, independent of speed or weapon pose.
    for (int r = 1; r < rows; ++r)
        for (int c = 0; c < columns; ++c) {
            auto &l = cloth[r * columns + std::max(0, c - 1)],
                 &h = cloth[r * columns + std::min(columns - 1, c + 1)];
            auto &t = cloth[(r - 1) * columns + c], &b = cloth[std::min(r + 1, rows - 1) * columns + c];
            float ux = h.x - l.x, uy = h.y - l.y, uz = h.z - l.z, vx = b.x - t.x, vy = b.y - t.y,
                  vz = b.z - t.z;
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            float length = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (length > .00001f) {
                const auto &sewn = rest[r * columns + c].normal;
                float mix = std::min(1.f, float(r) / 3.f);
                mix *= mix * (3.f - 2.f * mix);
                nx = (1.f - mix) * sewn[0] + mix * nx / length;
                ny = (1.f - mix) * sewn[1] + mix * ny / length;
                nz = (1.f - mix) * sewn[2] + mix * nz / length;
                float norm = std::max(.00001f, std::sqrt(nx * nx + ny * ny + nz * nz));
                auto &n = cloth[r * columns + c].normal;
                n[0] = nx / norm;
                n[1] = ny / norm;
                n[2] = nz / norm;
            }
        }
}

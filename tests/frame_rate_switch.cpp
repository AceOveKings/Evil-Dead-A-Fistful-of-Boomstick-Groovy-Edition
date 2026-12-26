// Exercise the real presenter with a software D3D device and a synthetic clock.
#include "frame_interpolation.h"
#include "platform/host_time.h"
#include <cstdio>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
static uint64_t now = 1000000000;
extern "C" uint64_t xbox_HostNowNs() { return now; }

int main() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                 D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;

    // A menu suspends interpolation. Selecting 30/60 releases the history.
    // A subsequent high frame rate must work at either the old or a new size.
    struct Mode { unsigned rate, width, height; };
    const Mode modes[] = {{60,96,54}, {120,96,54}, {0,96,54}, {120,96,54},
                          {60,96,54}, {90,96,54}, {30,64,48}, {240,64,48},
                          {90,128,72}, {60,128,72}};
    for (const auto &mode : modes) {
        frame_interpolation_set_rate(mode.rate);
        const bool active = mode.rate > 60;
        if (frame_interpolation_rate() != (active ? mode.rate : 0u)) return 2;
        if (!active) frame_interpolation_reset();
        std::vector<uint32_t> pixels(mode.width * mode.height, 0xff336699u);
        for (int frame = 0; frame < 3; ++frame) {
            now += 16666667;
            const bool staged = frame_interpolation_stage(device.Get(), context.Get(),
                pixels.data(), mode.width, mode.height, now) != 0;
            if (staged != active || (frame_interpolation_due(now, 1) != 0) != active) return 3;
            if (!active) continue;
            frame_interpolation_bind(context.Get(), now);
            ComPtr<ID3D11ShaderResourceView> latest;
            context->PSGetShaderResources(1, 1, &latest);
            if (!latest) return 4;
            ComPtr<ID3D11Resource> resource;
            ComPtr<ID3D11Texture2D> texture;
            latest->GetResource(&resource);
            if (FAILED(resource.As(&texture))) return 5;
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            if (desc.Width != mode.width || desc.Height != mode.height) return 6;
            context->ClearState();
            frame_interpolation_presented(now, 1);
        }
    }
    frame_interpolation_shutdown();
    std::puts("Presenter rate changes, pauses, resizes and restarts passed.");
}

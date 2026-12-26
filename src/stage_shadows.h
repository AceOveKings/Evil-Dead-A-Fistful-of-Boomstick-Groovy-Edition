#pragma once
#include <array>
#include <d3d11.h>
#include <vector>
#include <unordered_set>
#include <wrl/client.h>
#include "stage_lighting.h"

struct StageShadowFixture {
    std::array<float,3> position;
    float radius;
    unsigned id;
    float strength;
};
struct StageShadowLights {
    std::array<float,3> focus, direction;
    std::array<StageShadowFixture,3> fixtures{};
    unsigned count{};
    float keyExtent=115;
};
StageShadowLights stage_shadow_lights();
bool opaque_shadow_texture(DXGI_FORMAT format,unsigned width,unsigned height,const D3D11_SUBRESOURCE_DATA &pixels);
struct StageCasterSource {uint64_t id; uint32_t base, bytes, geometryEnd;};
StageCasterSource stage_caster_source();
unsigned stage_caster_material(uint32_t offset);
bool stage_shadow_caster(unsigned frame,unsigned surface,unsigned texture,unsigned role);
void bind_stage_shadow_camera(ID3D11DeviceContext *ctx);

// The camera and the light passes consume the same posed triangle list.
class StageShadows {
public:
    bool initialize(ID3D11Device *device, ID3DBlob *vertexCode, ID3DBlob *cutoutCode);
    void collect(unsigned frame, const Nv2aSurface &surface, const Nv2aBatch &batch,
                 ID3D11ShaderResourceView *texture, ID3D11SamplerState *sampler, bool opaqueTexture);
    void render(ID3D11Device *device, ID3D11DeviceContext *ctx, unsigned frame, unsigned width, unsigned height);
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Vertex {float x,y,z,u,v,alpha;};
    struct Cutout {
        unsigned first,count; float threshold; unsigned comparison;
        Ptr<ID3D11ShaderResourceView> texture;
        Ptr<ID3D11SamplerState> sampler;
    };
    struct Range {unsigned first,count; std::array<float,3> center,extent;};
    void prepareScenery(ID3D11Device *device,unsigned frame);
    uint64_t sceneryId{};
    unsigned attempted=~0u;
    Ptr<ID3D11Buffer> scenery;
    std::unordered_set<unsigned> staticStreams;
    std::vector<Range> regions;
    Ptr<ID3D11InputLayout> layout;
    Ptr<ID3D11VertexShader> vertexShader;
    Ptr<ID3D11PixelShader> cutoutShader;
    std::array<Ptr<ID3D11DepthStencilView>,4> depth;
    std::array<Ptr<ID3D11DepthStencilView>,4> staticDepth;
    std::array<std::array<float,16>,4> bakedProjection{};
    std::array<bool,4> bakedValid{};
    Ptr<ID3D11Texture2D> liveAtlas,staticAtlas;
    Ptr<ID3D11ShaderResourceView> atlas;
    Ptr<ID3D11RasterizerState> rasterizer;
    Ptr<ID3D11SamplerState> filter;
    Ptr<ID3D11Buffer> views, draw, buffer;
    unsigned capacity{}, collectedFrame=~0u;
    std::vector<Vertex> solid, cutout;
    std::vector<Cutout> batches;
};

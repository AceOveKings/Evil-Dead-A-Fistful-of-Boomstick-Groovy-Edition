#include "wardrobe_portal.h"
#include "sword_lightning.h"
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

extern "C" ptrdiff_t xbox_GetMemoryOffset(void);

namespace {
using Microsoft::WRL::ComPtr;
struct VortexFrame {
    float center[4];  // Projected center in homogeneous clip space.
    float extent[4];  // Projected oval half-axes, pull and ejection pulse.
    float phase[4];   // Time, opacity, winding angle and rim flash.
};

constexpr char shader[] = R"(
cbuffer Vortex : register(b1) { float4 center, extent, phase; }
Texture2DArray<float4> electric : register(t4);
SamplerState electricSampler : register(s4);
struct Vertex { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
Vertex vortexVS(uint id : SV_VertexID) {
    float2 corners[6]={float2(-1,-1),float2(-1,1),float2(1,-1),
                       float2(1,-1),float2(-1,1),float2(1,1)};
    Vertex v;
    v.uv=corners[id];
    v.pos=center;
    v.pos.xy+=v.uv*extent.xy;
    return v;
}
float band(float x,float width) { return exp2(-x*x/(width*width)); }
float noise1(float n) { return frac(sin(n*17.13+3.17)*4171.37); }
float zig(float u,float teeth,float seed) {
    float x=u*teeth, k=floor(x);
    return lerp(noise1(seed+k),noise1(seed+k+1),frac(x))-.5;
}
// Each stretch of rim discharges independently. A fork starts on the trunk,
// bends away from it, then dies with the same pulse.
float discharge(float angle,float dr,float time,float count,float seed,float charge,float aa) {
    float sector=frac(angle)*count, id=floor(sector)+seed, u=frac(sector);
    float beat=time*(1.45+.55*noise1(id))+noise1(id+32);
    float eventSeed=id*19+floor(beat)*3.1, age=frac(beat);
    float gate=smoothstep(0,.075,age)*(1-smoothstep(.16,.65,age));
    gate*=smoothstep(.23-charge*.20,.58-charge*.29,noise1(eventSeed));
    float shape=sin(3.141593*u);
    float arc=shape*(.045+.13*noise1(eventSeed+1)+.16*zig(u,8,eventSeed)+.06*zig(u,17,eventSeed+9));
    float d=dr-arc, width=max(.006,min(.024,aa*.72));
    float4 strand=electric.SampleLevel(electricSampler,float3(u,.5-d/.10,0),0);
    float envelope=smoothstep(.015,.15,u)*(1-smoothstep(.84,.99,u));
    float trunk=(1.04*band(d,width)+.35*band(d,.028)+.48*strand.r*strand.a)*envelope;
    float split=saturate((u-.40)/.43);
    float branch=d-split*(.10+.12*noise1(eventSeed+17)+.06*zig(u,14,eventSeed+7));
    float fork=band(branch,width*.83)*smoothstep(.39,.44,u)*(1-smoothstep(.66,.86,u));
    float2 flashUV=float2((u-.42)*4.8,(dr-arc)*5.5)+.5;
    float4 flash=electric.SampleLevel(electricSampler,float3(saturate(flashUV),1),0);
    return gate*(trunk+.91*fork+.68*flash.r*flash.a*(1-smoothstep(.08,.32,age)));
}
float4 vortexPS(Vertex input) : SV_Target {
    float2 p=input.uv;
    float r=length(p), t=phase.x;
    float a=atan2(p.y,p.x+.000001)+phase.z;
    // Irregular folded lip. Angular harmonics meet continuously at the seam.
    float lip=.68+.045*sin(3*a-1.7*t)+.026*sin(5*a+1.3*t)+.016*sin(8*a-.9*t);
    float dr=r-lip;
    float coil=3*a+11*r-2.7*t+.72*sin(2*a-5*r+t);
    float fold=pow(.5+.5*cos(coil),4);
    float strands=pow(.5+.5*cos(7*a+19*r-4*t+.8*sin(coil)),9);
    float veil=band(dr,.145);
    float filament=band(dr,.021)*(.34+.66*fold);
    float cavity=1-smoothstep(.28,.64,r);
    float throat=band(r-.40,.21)*(.17+.75*fold);
    float outer=band(dr-.13,.13)*strands;
    float spark=pow(.5+.5*cos(15*a-2*t+4*r),19)*band(dr-.12-.055*sin(5*a+t),.018);
    float charge=saturate(extent.z+.9*extent.w+.55*phase.w), angle=a/6.283185+.5;
    float aa=fwidth(r);
    float bolts=discharge(angle,dr,t,5,4,charge,aa)
              +(.55+.30*charge)*discharge(.17-angle,-dr,t,4,18,charge,aa);
    float alpha=saturate(.86*cavity+.78*veil+.60*throat+.44*outer+.62*spark+bolts);
    alpha*=phase.y;
    clip(alpha-.008);
    float3 col=lerp(float3(.014,.027,.032),float3(.055,.29,.24),throat+.45*veil);
    col+=float3(.18,.48,.34)*veil*(.36+fold+.40*strands);
    col+=float3(.59,.77,.49)*filament+float3(.40,.50,.27)*(outer+.9*spark);
    col+=float3(.15,.32,.25)*(extent.z*.45+extent.w*.6)*veil;
    col+=float3(.67,.96,1.0)*bolts;
    col+=float3(.24,.56,.42)*phase.w*(filament+.38*veil);
    return float4(col,alpha);
}
)";

struct VortexRenderer {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11ShaderResourceView> lightning;
    ComPtr<ID3D11SamplerState> sampler;

    void loadLightning(ID3D11Device *device) {
        // The shipped SFX bank contains the hand-painted bolt and fork flash at 87 and 88.
        std::ifstream in("game/GFX/SFX.xmf",std::ios::binary|std::ios::ate);
        const std::streamoff length=in.tellg();
        if (length<40 || length>16*1024*1024) return;
        std::vector<uint8_t> data(static_cast<size_t>(length));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(data.data()),length) || memcmp(data.data(),"XMF1",4)) return;
        auto word=[&](size_t at) { uint32_t n; memcpy(&n,data.data()+at,4); return n; };
        const size_t tx=size_t(40)+word(20)+word(24)+word(28), fx=tx+word(32);
        if (word(16)<=88 || tx+4+89*16>fx || fx+4>data.size() ||
            memcmp(data.data()+tx,"TXMF",4) || memcmp(data.data()+fx,"FXMF",4)) return;
        D3D11_SUBRESOURCE_DATA tiles[2]{};
        for (unsigned i=0;i<2;++i) {
            const size_t entry=tx+4+(87+i)*16, desc=tx+word(entry+4);
            if (desc+20>fx) return;
            const uint32_t format=word(desc+12);
            const size_t pixels=fx+word(desc+4);
            if (((format>>8)&127)!=15 || ((format>>20)&255)!=0x66 || pixels+4096>data.size()) return;
            tiles[i]={data.data()+pixels,256,4096};
        }
        D3D11_TEXTURE2D_DESC texture{};
        texture.Width=texture.Height=64; texture.MipLevels=1; texture.ArraySize=2;
        texture.Format=DXGI_FORMAT_BC3_UNORM; texture.SampleDesc.Count=1;
        texture.Usage=D3D11_USAGE_IMMUTABLE; texture.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> sheet;
        D3D11_SAMPLER_DESC sample{};
        sample.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sample.ComparisonFunc=D3D11_COMPARISON_NEVER;
        if (SUCCEEDED(device->CreateTexture2D(&texture,tiles,&sheet)) &&
            SUCCEEDED(device->CreateSamplerState(&sample,&sampler)))
            device->CreateShaderResourceView(sheet.Get(),nullptr,&lightning);
    }

    bool load(ID3D11Device *device,const char *source=shader,bool additive=false) {
        auto compile=[source](const char *entry,const char *profile,ComPtr<ID3DBlob> &code) {
            ComPtr<ID3DBlob> error;
            const HRESULT hr=D3DCompile(source,strlen(source),"Lightning",nullptr,nullptr,
                entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
            if (FAILED(hr) && error) std::fprintf(stderr,"[WARDROBE] %s\n",static_cast<const char*>(error->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        ComPtr<ID3DBlob> v,p;
        if (!compile(additive ? "bladeVS" : "vortexVS","vs_4_0",v) ||
            !compile(additive ? "bladePS" : "vortexPS","ps_4_0",p) ||
            FAILED(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs)) ||
            FAILED(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps))) return false;
        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth=additive ? 4*sizeof(::lightning::Clip) : sizeof(VortexFrame);
        buffer.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_DEPTH_STENCIL_DESC z{};
        z.DepthEnable=TRUE; z.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        D3D11_BLEND_DESC b{};
        auto &rt=b.RenderTarget[0];
        rt.BlendEnable=TRUE; rt.SrcBlend=D3D11_BLEND_SRC_ALPHA; rt.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
        rt.SrcBlendAlpha=D3D11_BLEND_ONE; rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        if (additive) {
            rt.SrcBlend=rt.DestBlend=D3D11_BLEND_ONE;
            rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_RED|D3D11_COLOR_WRITE_ENABLE_GREEN|D3D11_COLOR_WRITE_ENABLE_BLUE;
        }
        loadLightning(device);
        return SUCCEEDED(device->CreateBuffer(&buffer,nullptr,&constants)) &&
               SUCCEEDED(device->CreateBlendState(&b,&blend)) && SUCCEEDED(device->CreateDepthStencilState(&z,&depth));
    }
};
}

#include "sword_lightning.inc"

static VortexRenderer portalRenderer;
bool prepare_wardrobe_vortex(ID3D11Device *device) {
    static ID3D11Device *owner=nullptr;
    static bool ready=false;
    if (owner!=device) {
        owner=device; portalRenderer=VortexRenderer{};
        ready=portalRenderer.load(device);
        if (!ready) std::fprintf(stderr,"[WARDROBE] Could not initialize vortex graphics\n");
    }
    return ready;
}

void draw_wardrobe_vortex(ID3D11Device *device,ID3D11DeviceContext *ctx,const Nv2aSurface &surface,
                          VortexFootprint &footprint) {
    WardrobeVortex portal;
    if (!wardrobe_vortex_frame(portal)) return;
    const auto ram=xbox_GetMemoryOffset();
    const auto *v=reinterpret_cast<const float*>(ram+0x1651df4);
    const auto *p=reinterpret_cast<const float*>(ram+0x1370340);
    if (!(p[0]>1 && p[5]<-1 && p[11]==1 && p[14]>0)) return;
    double eye[3]={v[12],v[13],v[14]};
    for (unsigned j=0;j<3;++j)
        for (unsigned i=0;i<3;++i) eye[j]+=double(portal.center[i])*v[4*i+j];
    if (!(eye[2]>1)) return;
    const float sx=2.f*surface.aa_sx*p[0]/surface.width, sy=-2.f*surface.aa_sy*p[5]/surface.height;
    const double depthRange=((surface.format>>4)&15)==1 ? 65535. : 16777215.;
    const float breath=.15f*std::sin(2.3f*portal.time);
    // Unwind a narrow spark into the familiar oval. Animate the real bounds
    // too, keeping the interpolation footprint aligned with the visible rim.
    const float open=portal.openness, flash=4.f*open*(1.f-open);
    const float width=.10f+.90f*open, height=.20f+.80f*open+.14f*flash;
    VortexFrame frame{
        {float(eye[0]*sx),float(eye[1]*sy),float(eye[2]*(1.-p[10]/depthRange)-p[14]/depthRange),float(eye[2])},
        {sx*width*(5.2f+breath+4.3f*portal.pull+1.2f*portal.burst),
         sy*height*(6.5f+breath+3.9f*portal.pull+1.45f*portal.burst),portal.pull,portal.burst},
        {portal.time,open,3.5f*(1.f-open),flash}
    };
    if (!prepare_wardrobe_vortex(device)) return;
    auto &renderer=portalRenderer;
    ctx->UpdateSubresource(renderer.constants.Get(),0,nullptr,&frame,0,0);
    ctx->VSSetConstantBuffers(1,1,renderer.constants.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,renderer.constants.GetAddressOf());
    ctx->OMSetDepthStencilState(renderer.depth.Get(),0);
    ctx->OMSetBlendState(renderer.blend.Get(),nullptr,~0u);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(renderer.vs.Get(),nullptr,0);
    ctx->PSSetShader(renderer.ps.Get(),nullptr,0);
    ctx->PSSetShaderResources(4,1,renderer.lightning.GetAddressOf());
    ctx->PSSetSamplers(4,1,renderer.sampler.GetAddressOf());
    ctx->Draw(6,0);
    // The translucent quad tests depth but doesn't write it. Retain its
    // projection so the camera pass can keep the vortex on its own plane.
    const float z=frame.center[3];
    footprint={.5f+.5f*frame.center[0]/z,.5f-.5f*frame.center[1]/z,
               2*z/frame.extent[0],2*z/frame.extent[1],z};
}

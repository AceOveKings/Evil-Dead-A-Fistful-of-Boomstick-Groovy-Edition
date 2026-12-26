#include "survival_arena.h"
#include "stage_lighting.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
struct Frame {
    float view[3][4], projection[4], origin[4], span[4], up[4], material[4];
};
constexpr char shader[]=R"(
cbuffer Wall : register(b1) {
    float4 vx,vy,vz,projection,origin,span,up,material;
};
struct Pixel { float4 clip:SV_Position; float2 uv:TEXCOORD0; };
Pixel wallVS(uint id:SV_VertexID) {
    Pixel result;
    float2 uv=float2(id==1 || id==4 || id==5,id==2 || id==3 || id==5);
    float4 pointWS=float4(origin.xyz+uv.x*span.xyz+uv.y*up.xyz,1);
    float3 eye=float3(dot(pointWS,vx),dot(pointWS,vy),dot(pointWS,vz));
    result.clip=float4(eye.xy*projection.xy+material.yz*eye.z,eye.z*projection.z-projection.w,eye.z);
    result.uv=uv;
    return result;
}
Texture2D swirl:register(t4);
Texture2D mist:register(t5);
Texture2D bolt:register(t6);
SamplerState repeatSampler:register(s4);
float4 wallPS(Pixel input):SV_Target {
    float2 uv=input.uv;
    float2 pos=uv*float2(span.w,up.w);
    float t=material.x;
    // Drift a pair of spectral currents around turning knots in the veil.
    float edge=1-uv.y;
    float2 q=pos/float2(48,up.w);
    float2 warp=float2(.035*sin(pos.y*.33+t),.06*sin(pos.x*.17-t*.85));
    float2 p=float2(frac(q.x+.3)-.5,q.y-.5);
    float c=cos(t*.41), s=sin(t*.41);
    float4 vortex=swirl.Sample(repeatSampler,.5+mul(float2x2(c,-s,s,c),p)*.94);
    float4 trail=mist.Sample(repeatSampler,q*float2(.86,1.12)+warp+float2(.055*t,-.14));
    float4 flame=mist.Sample(repeatSampler,warp.yx+float2(-q.x*1.65+.095*t,uv.y*.91+.23));
    float4 spark=bolt.Sample(repeatSampler,float2(q.x*.8-.1*t,uv.y+warp.y-.13));
    float fold=vortex.a*saturate(1.6-length(p)*3.1);
    float ink=saturate(.7*fold+.3*flame.a+.2*trail.a);
    float light=trail.a*(.2+.7*flame.a)+.39*flame.a+.6*fold;
    float flash=pow(saturate(.5+.5*cos(t*1.7+q.x*3.4)),12);
    float3 color=lerp(float3(.009,.021,.033),float3(.03,.52,.33),saturate(light*.75));
    color+=float3(.43,.83,.77)*(vortex.g*fold*3+spark.a*flash*.54);
    float alpha=smoothstep(0,.31,edge+warp.y+trail.a*.13)*saturate(.37+.55*ink+.22*light);
    clip(alpha-.035);
    return float4(color,alpha);
}
)";

struct Walls {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11ShaderResourceView> textures[3];
    ComPtr<ID3D11SamplerState> sampler;

    // Read just the requested retail tiles. No art is added to the release.
    bool tile(ID3D11Device *device,unsigned slot,const char *path,unsigned id) {
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        const std::streamoff length=in.tellg();
        if (length<44 || length>64*1024*1024) return false;
        auto read=[&](size_t at,void *dest,size_t bytes) {
            return at+bytes<=size_t(length) && in.seekg(at).read(static_cast<char*>(dest),bytes);
        };
        uint32_t header[11],tag,format[4],offset;
        if (!read(0,header,sizeof header) || id>=header[4]) return false;
        if (memcmp(header,"XMF1",4)) return false;
        const size_t tx=size_t(40)+header[5]+header[6]+header[7];
        const size_t fx=tx+header[8];
        if (!read(tx,&tag,4) || memcmp(&tag,"TXMF",4) || !read(fx,&tag,4) || memcmp(&tag,"FXMF",4) ||
            !read(tx+8+16*id,&offset,4) || tx+offset+16>fx || !read(tx+offset,format,sizeof format)) return false;
        unsigned size=1u<<((format[3]>>20)&15);
        if (((format[3]>>8)&127)!=15 || size!=(1u<<((format[3]>>24)&15)) ||
            size<4 || size>512) return false;
        const unsigned pitch=size*4;
        std::vector<uint8_t> data(pitch*size/4);
        if (!read(fx+format[1],data.data(),data.size())) return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=size; d.MipLevels=1; d.ArraySize=1;
        d.Format=DXGI_FORMAT_BC3_UNORM; d.SampleDesc.Count=1;
        d.Usage=D3D11_USAGE_IMMUTABLE; d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{data.data(),pitch,0};
        ComPtr<ID3D11Texture2D> texture;
        return SUCCEEDED(device->CreateTexture2D(&d,&init,&texture)) &&
               SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&textures[slot]));
    }

    bool load(ID3D11Device *device) {
        auto compile=[](const char *entry,const char *target,ComPtr<ID3DBlob> &code) {
            ComPtr<ID3DBlob> error;
            HRESULT hr=D3DCompile(shader,sizeof(shader)-1,"Survival walls",nullptr,nullptr,entry,target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
            if (FAILED(hr) && error) std::fprintf(stderr,"[SURVIVAL] %s\n",static_cast<const char*>(error->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        ComPtr<ID3DBlob> v,p;
        if (!compile("wallVS","vs_4_0",v) || !compile("wallPS","ps_4_0",p) ||
            FAILED(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs)) ||
            FAILED(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps))) return false;
        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth=sizeof(Frame); buffer.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_BLEND_DESC b{};
        auto &rt=b.RenderTarget[0];
        rt.BlendEnable=TRUE; rt.SrcBlend=D3D11_BLEND_SRC_ALPHA; rt.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
        rt.SrcBlendAlpha=D3D11_BLEND_ONE; rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        D3D11_SAMPLER_DESC sample{};
        sample.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        sample.ComparisonFunc=D3D11_COMPARISON_NEVER;
        const char *sfx="game/GFX/SFX.xmf";
        if (!tile(device,0,sfx,80) || !tile(device,1,sfx,13) || !tile(device,2,sfx,87)) {
            std::fprintf(stderr,"[SURVIVAL] Missing wall texture\n");
            return false;
        }
        return SUCCEEDED(device->CreateBuffer(&buffer,nullptr,&constants)) &&
               SUCCEEDED(device->CreateSamplerState(&sample,&sampler)) &&
               SUCCEEDED(device->CreateBlendState(&b,&blend));
    }
};
}

void draw_survival_walls(ID3D11Device *device,ID3D11DeviceContext *ctx,const Nv2aSurface &surface,
                         const survival::Arena &arena,const stage_camera::Snapshot &camera,float biasX,float biasY) {
    const auto *v=camera.view.data(), *p=camera.projection.data();
    if (!(p[0]>1 && p[5]<-1 && p[11]==1 && p[14]>0)) return;
    static ID3D11Device *owner=nullptr;
    static Walls walls;
    static bool ready=false;
    if (owner!=device) {
        owner=device; walls=Walls{};
        ready=walls.load(device);
        if (!ready) std::fprintf(stderr,"[SURVIVAL] Could not initialize walls\n");
    }
    if (!ready) return;
    Frame frame{};
    for (unsigned j=0;j<3;++j) for (unsigned i=0;i<4;++i)
        frame.view[j][i]=v[4*i+j];
    const float range=((surface.format>>4)&15)==1 ? 65535.f : 16777215.f;
    frame.projection[0]=2.f*surface.aa_sx*p[0]/surface.width;
    frame.projection[1]=-2.f*surface.aa_sy*p[5]/surface.height;
    frame.projection[2]=1-p[10]/range; frame.projection[3]=p[14]/range;
    frame.material[0]=survival::elapsed();
    frame.material[1]=biasX;
    frame.material[2]=biasY;
    ctx->VSSetConstantBuffers(1,1,walls.constants.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,walls.constants.GetAddressOf());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(walls.vs.Get(),nullptr,0);
    ctx->PSSetShader(walls.ps.Get(),nullptr,0);
    ID3D11ShaderResourceView *tiles[3]{};
    for (unsigned i=0;i<3;++i) tiles[i]=walls.textures[i].Get();
    ctx->PSSetShaderResources(4,3,tiles);
    ctx->PSSetSamplers(4,1,walls.sampler.GetAddressOf());
    ctx->OMSetBlendState(walls.blend.Get(),nullptr,~0u);
    // The geometry stays on the physical seal. Only the texture flows.
    for (unsigned i=0;i<arena.count;++i) {
        const auto &gate=arena.gates[i];
        frame.origin[0]=gate.x; frame.origin[1]=gate.ground; frame.origin[2]=gate.z;
        frame.span[0]=gate.x2-gate.x;
        frame.span[2]=gate.z2-gate.z;
        frame.span[3]=std::hypot(frame.span[0],frame.span[2]);
        frame.up[1]=frame.up[3]=gate.height;
        ctx->UpdateSubresource(walls.constants.Get(),0,nullptr,&frame,0,0);
        ctx->Draw(6,0);
    }
    ID3D11ShaderResourceView *empty[3]{};
    ctx->PSSetShaderResources(4,3,empty);
    ID3D11Buffer *none=nullptr;
    ctx->VSSetConstantBuffers(1,1,&none);
    ctx->PSSetConstantBuffers(1,1,&none);
}

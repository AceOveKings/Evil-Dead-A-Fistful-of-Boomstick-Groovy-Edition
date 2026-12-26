#pragma once
// A low-resolution, world-aligned environment map for rough metal and polished paint.
// The existing scanout readback supplies the samples without another GPU readback.
#include "stage_lighting.h"

class SceneReflections {
    static constexpr unsigned width = 64, height = 32;
    using Vec = std::array<float,3>;
    struct Camera { float axis[3][4]{}, projection[4]{}; };
    Camera camera{};
    std::array<Vec,width*height> directions{};
    std::array<uint32_t,width*height> colors{};
    std::array<bool,width*height> observed{};
    Microsoft::WRL::ComPtr<ID3D11Buffer> uniforms;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
    Vec lastPosition{};
    unsigned prepared = ~0u;
    uint64_t generation = 0;
    uint64_t lastCapture = 0;
    bool live = false, filled = false, sampleWorld = false;

    bool initialize(ID3D11Device *device) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width=width; d.Height=height; d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM; d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_BUFFER_DESC b{};
        b.ByteWidth=sizeof(Camera); b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SAMPLER_DESC s{};
        s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU=D3D11_TEXTURE_ADDRESS_WRAP;
        s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP; s.ComparisonFunc=D3D11_COMPARISON_ALWAYS;
        if (FAILED(device->CreateBuffer(&b,nullptr,uniforms.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateSamplerState(&s,sampler.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateTexture2D(&d,nullptr,texture.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,view.ReleaseAndGetAddressOf()))) return false;
        for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
            float lat=(y+.5f)*3.14159265f/height, lon=((x+.5f)/width-.5f)*6.2831853f;
            directions[y*width+x]={std::sin(lat)*std::cos(lon),std::cos(lat),std::sin(lat)*std::sin(lon)};
        }
        return true;
    }
public:
    void bind(ID3D11DeviceContext *ctx) const {
        ctx->PSSetConstantBuffers(1,1,uniforms.GetAddressOf());
        ctx->PSSetSamplers(4,1,sampler.GetAddressOf());
        ctx->PSSetShaderResources(4,1,view.GetAddressOf());
    }
    bool prepare(ID3D11Device *device,ID3D11DeviceContext *ctx,unsigned frame,unsigned w,unsigned h) {
        if (prepared == frame) return live && filled;
        prepared=frame; live=false;
        const auto &world=stage_world_camera(frame);
        const auto &matrix=world.view;
        const auto &p=world.projection;
        if (!world.stage || !w || !h || !(p[0]>1 && p[5]<-1 && p[11]==1)) return false;
        // Use the world lens even during cutscenes or possession. The actor
        // pointer and the pickup preview camera are not scene identifiers.
        Vec position{};
        float travel=0;
        for (unsigned i=0;i<3;++i) {
            for (unsigned j=0;j<3;++j) {
                camera.axis[i][j]=matrix[j*4+i];
                position[i]-=matrix[4*i+j]*matrix[12+j];
            }
            float delta=position[i]-lastPosition[i]; travel+=delta*delta;
        }
        if (world.generation!=generation || travel>160*160) {
            observed.fill(false); filled=false; lastCapture=0;
        }
        lastPosition=position; generation=world.generation;
        sampleWorld=!world.overlay;
        camera.projection[0]=2.f/w; camera.projection[1]=2.f/h;
        camera.projection[2]=320.f/p[0]; camera.projection[3]=-240.f/p[5];
        if (!view && !initialize(device)) return false;
        ctx->UpdateSubresource(uniforms.Get(),0,nullptr,&camera,0,0);
        live=true; return filled;
    }
    void capture(ID3D11DeviceContext *ctx,unsigned frame,uint64_t now,const D3D11_MAPPED_SUBRESOURCE &m,unsigned w,unsigned h) {
        if (frame!=prepared || !live || !sampleWorld || now-lastCapture<100000000ull) return;
        lastCapture=now;
        auto sample=[&](float u,float v) {
            unsigned sum[3]{};
            for (float dy : {-.017f,.017f}) for(float dx : {-.014f,.014f}) {
                unsigned x=unsigned((u+dx)*w),y=unsigned((v+dy)*h);
                auto pixel=static_cast<const uint8_t *>(m.pData)+size_t(y)*m.RowPitch+size_t(x)*4;
                for(unsigned k=0;k<3;++k) sum[k]+=pixel[k];
            }
            return 0xff000000u | (sum[0]/4) | (sum[1]/4<<8) | (sum[2]/4<<16);
        };
        std::array<uint32_t,height> ambient{};
        for(unsigned y=0;y<height;++y) {
            float v=.17f+.66f*y/(height-1);
            auto a=sample(.18f,v),b=sample(.82f,v);
            ambient[y]=(a&b)+(((a^b)&0xfefefefeu)>>1);
        }
        // A probe updates at 10 Hz. Dampen abrupt changes at its sampling
        // boundary, including cells that were outside the previous view.
        auto update=[&](unsigned i,uint32_t c) {
            const uint32_t a=colors[i];
            colors[i]=filled ? (a&c)+(((a^c)&0xfefefefeu)>>1) : c;
        };
        for(unsigned i=0;i<colors.size();++i) {
            auto axis=[&](unsigned n) { const auto &a=camera.axis[n]; const auto &v=directions[i];
                return a[0]*v[0]+a[1]*v[1]+a[2]*v[2]; };
            float z=axis(2);
            if(z>.05f) {
                float u=.5f+.5f*axis(0)/(z*camera.projection[2]);
                float v=.5f-.5f*axis(1)/(z*camera.projection[3]);
                if(u>.08f && u<.92f && v>.12f && v<.85f && (std::abs(u-.5f)>.1f || v<.36f)) {
                    update(i,sample(u,v)); observed[i]=true; continue;
                }
            }
            if (!observed[i]) update(i,ambient[i/width]);
        }
        ctx->UpdateSubresource(texture.Get(),0,nullptr,colors.data(),width*4,0);
        filled=true;
    }
};

#include "frame_motion.h"
#include "frame_interpolation_shaders.h"
#include "platform/host_time.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <utility>
using Microsoft::WRL::ComPtr;
namespace {
constexpr uint64_t guestPeriod=1000000000ull/60;
std::atomic<unsigned> requested{};
struct Picture {
    ComPtr<ID3D11Texture2D> full,world,ink;
    ComPtr<ID3D11ShaderResourceView> fullView,worldView,inkView;
    FrameCamera camera{}; uint64_t time{}; bool hasInk{};
};
Picture older,newer;
struct Shared {
    ComPtr<ID3D11Texture2D> write,read;
    ComPtr<IDXGIKeyedMutex> writeKey,readKey;
    ComPtr<ID3D11Device> producer,consumer;
    HANDLE handle{}; uint32_t w{},h{}; uint64_t stamp{}; FrameCamera camera{};
    bool twoLayers{},hasInk{};
};
std::array<Shared,3> bridge;
std::mutex bridgeLock;
unsigned nextSlot,width,height,rate;
bool attempted,pair,pending;
uint64_t deadline;
float lastPhase;
HANDLE timer;
PresentationUniforms uniforms{};
ComPtr<ID3D11PixelShader> shader;
ComPtr<ID3D11SamplerState> sampler;
ComPtr<ID3D11Buffer> constants;
bool shaders(ID3D11Device *dev) {
    if(attempted)return constants!=nullptr;
    attempted=true; ComPtr<ID3DBlob> blob,error;
    // The host's full scanout has already been display-corrected. The world
    // and premultiplied glyphs are still in the native framebuffer color space.
    const char *setting=std::getenv("RECOMP_DISPLAY_GAMMA");
    const double gamma=setting?std::atof(setting):1.;
    uniforms.inverseGamma=float(gamma>=.5 && gamma<=3. ? 1./gamma : 1.);
    if(FAILED(D3DCompile(interpolationShader,sizeof(interpolationShader)-1,"camera present",nullptr,nullptr,
        "interpolate","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error))) {
        if(error) std::fprintf(stderr,"[Present shader] %s\n",static_cast<const char*>(error->GetBufferPointer()));
        return false;
    }
    D3D11_SAMPLER_DESC s{};s.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(uniforms);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    return SUCCEEDED(dev->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&shader))&&
        SUCCEEDED(dev->CreateSamplerState(&s,&sampler))&&SUCCEEDED(dev->CreateBuffer(&b,nullptr,&constants));
}
bool resize(ID3D11Device *dev,unsigned w,unsigned h){
    if(w==width&&h==height)return true;
    D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    Picture f[2];
    for(auto &p:f)if(FAILED(dev->CreateTexture2D(&d,nullptr,&p.full))||FAILED(dev->CreateTexture2D(&d,nullptr,&p.world))||
        FAILED(dev->CreateShaderResourceView(p.full.Get(),nullptr,&p.fullView))||FAILED(dev->CreateShaderResourceView(p.world.Get(),nullptr,&p.worldView)))return false;
    older=std::move(f[0]);newer=std::move(f[1]);width=w;height=h;deadline=0;return true;
}
bool readWorld(ID3D11Device *dev,ID3D11DeviceContext *ctx,Picture &p) {
    std::lock_guard<std::mutex> lock(bridgeLock);
    for(auto &s:bridge) if(s.stamp==p.time && s.w==width && s.h==height && s.handle){
        if(s.consumer.Get()!=dev){
            s.readKey.Reset();s.read.Reset();s.consumer.Reset();
            if(FAILED(dev->OpenSharedResource(s.handle,IID_PPV_ARGS(&s.read)))||FAILED(s.read.As(&s.readKey)))return false;
            s.consumer=dev;
        }
        if(s.hasInk && !p.inkView) {
            D3D11_TEXTURE2D_DESC d{};p.world->GetDesc(&d);
            ComPtr<ID3D11Texture2D> ink;
            if(FAILED(dev->CreateTexture2D(&d,nullptr,&ink)) ||
               FAILED(dev->CreateShaderResourceView(ink.Get(),nullptr,&p.inkView))) return false;
            p.ink=std::move(ink);
        }
        if(s.readKey->AcquireSync(1,0)!=S_OK)return false;
        D3D11_BOX box{0,0,0,width,height,1};
        ctx->CopySubresourceRegion(p.world.Get(),0,0,0,0,s.read.Get(),0,&box);
        if(s.hasInk) {
            box.top=height;box.bottom=2*height;
            ctx->CopySubresourceRegion(p.ink.Get(),0,0,0,0,s.read.Get(),0,&box);
        }
        s.readKey->ReleaseSync(0);p.camera=s.camera;p.hasInk=s.hasInk;return true;
    }
    return false;
}
}
extern "C" void frame_interpolation_share(ID3D11Device *dev,ID3D11DeviceContext *ctx,ID3D11Texture2D *src,ID3D11Texture2D *ink,uint64_t stamp,const FrameCamera *cam){
    std::unique_lock<std::mutex> lock(bridgeLock,std::try_to_lock);if(!lock)return;
    auto &s=bridge[nextSlot++%bridge.size()];D3D11_TEXTURE2D_DESC d{};src->GetDesc(&d);
    if(s.producer.Get()!=dev||s.w!=d.Width||s.h!=d.Height || (ink && !s.twoLayers)){
        s={}; d.CPUAccessFlags=0;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        d.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        const UINT h=d.Height;
        if(ink) {if(h>D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION/2)return;d.Height*=2;}
        ComPtr<IDXGIResource> res;
        if(FAILED(dev->CreateTexture2D(&d,nullptr,&s.write))||FAILED(s.write.As(&s.writeKey))||
           FAILED(s.write.As(&res))||FAILED(res->GetSharedHandle(&s.handle)))return;
        s.producer=dev;s.w=d.Width;s.h=h;s.twoLayers=ink!=nullptr;
    }
    if(s.writeKey->AcquireSync(0,0)!=S_OK && s.writeKey->AcquireSync(1,0)!=S_OK)return;
    // Both layers travel with one stamp and one mutex. Do not send an empty
    // second image on ordinary gameplay frames.
    ctx->CopySubresourceRegion(s.write.Get(),0,0,0,0,src,0,nullptr);
    if(ink)ctx->CopySubresourceRegion(s.write.Get(),0,0,s.h,0,ink,0,nullptr);
    s.writeKey->ReleaseSync(1);ctx->Flush();s.stamp=stamp;s.camera=*cam;s.hasInk=ink!=nullptr;
}
extern "C" void frame_interpolation_set_rate(unsigned fps){
    requested.store(std::min(240u,fps),std::memory_order_relaxed);
}
extern "C" unsigned frame_interpolation_rate(){
    const unsigned fps=requested.load(std::memory_order_relaxed);
    return fps>60 ? fps : 0;
}
extern "C" void frame_interpolation_reset(){
    older.time=newer.time=deadline=0;rate=0;pair=pending=false;
    const unsigned fps=requested.load(std::memory_order_relaxed);
    if (width && fps && fps<=60) {
        // The presenter owns its history. Shared copies are also used by
        // the game thread, so release them under the same lock as readWorld.
        older={}; newer={}; width=height=0;
        std::lock_guard<std::mutex> lock(bridgeLock);
        for (auto &slot:bridge) slot={};
    }
}
extern "C" int frame_interpolation_stage(ID3D11Device *dev,ID3D11DeviceContext *ctx,const uint32_t *pixels,unsigned w,unsigned h,uint64_t stamp){
    const unsigned selected=frame_interpolation_rate();
    if(!selected||!shaders(dev))return 0;
    if(rate!=selected)frame_interpolation_reset();
    if(!resize(dev,w,h))return 0;
    rate=selected;
    std::swap(older,newer);newer.time=stamp;newer.camera={};newer.hasInk=false;
    ctx->UpdateSubresource(newer.full.Get(),0,nullptr,pixels,w*4,0);
    bool hasWorld=readWorld(dev,ctx,newer);
    pair=older.time&&stamp>older.time&&stamp-older.time<3*guestPeriod;
    uniforms.usable=pair&&hasWorld&&cameraMove(uniforms,older.camera,newer.camera);
    uniforms.oldInk=older.hasInk?1.f:0.f;uniforms.newInk=newer.hasInk?1.f:0.f;
    if(!pair)deadline=0;
    pending=true;return 1;
}
extern "C" int frame_interpolation_due(uint64_t now,int repaint){return rate&&newer.time&&(repaint||(pending&&now>=deadline));}
extern "C" void frame_interpolation_bind(ID3D11DeviceContext *ctx,uint64_t now){
    uint64_t t=now>guestPeriod?now-guestPeriod:0;
    lastPhase=pair?std::clamp(float(double(t)-double(older.time))/float(newer.time-older.time),0.f,1.f):1.f;
    uniforms.phase=lastPhase;ctx->UpdateSubresource(constants.Get(),0,nullptr,&uniforms,0,0);
    ID3D11ShaderResourceView *v[]={older.fullView.Get(),newer.fullView.Get(),older.worldView.Get(),newer.worldView.Get(),
                                   older.hasInk?older.inkView.Get():nullptr,newer.hasInk?newer.inkView.Get():nullptr};
    ctx->PSSetShader(shader.Get(),nullptr,0);ctx->PSSetShaderResources(0,6,v);
    ctx->PSSetSamplers(0,1,sampler.GetAddressOf());ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
}
extern "C" void frame_interpolation_presented(uint64_t now, int success) {
    if (!rate) return;
    uint64_t period=1000000000ull/rate;
    if (!success || !deadline || now>deadline+4*period) deadline=now;
    do { deadline+=period; } while (deadline<=now);
    pending=success && pair && lastPhase<1.f;
    static FILE *trace=[] {
        const char *path=std::getenv("RECOMP_OUTPUT_FRAME_TIMES");
        return path ? std::fopen(path,"w") : nullptr;
    }();
    if (trace && success) {
        std::fprintf(trace,"%llu,%llu,%.4f,%u,%.0f,%g,%g,%u,%u\n",(unsigned long long)now,
                     (unsigned long long)newer.time,lastPhase,rate,uniforms.usable,uniforms.forward.rows[0][3],uniforms.forward.rows[1][3],
                     unsigned(older.hasInk),unsigned(newer.hasInk));
        static unsigned lines=0;
        if (++lines%120==0) std::fflush(trace);
    }
}
extern "C" void frame_interpolation_wait(HANDLE ready) {
    HANDLE handles[2]{};
    DWORD count=0, timeout=100;
    if (ready) handles[count++]=ready;
    if (pending && deadline) {
        uint64_t now=xbox_HostNowNs();
        if (now>=deadline) return;
        uint64_t wait=deadline-now;
        if (!timer) {
            timer=CreateWaitableTimerExW(nullptr,nullptr,0x2,TIMER_ALL_ACCESS);
            if (!timer) timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        }
        LARGE_INTEGER due{};
        due.QuadPart=-static_cast<LONGLONG>((wait+99)/100);
        if (timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)) handles[count++]=timer;
        else timeout=DWORD((wait+999999)/1000000);
    }
    MsgWaitForMultipleObjects(count,handles,FALSE,timeout,QS_ALLINPUT);
}

extern "C" void frame_interpolation_shutdown(){
    frame_interpolation_reset();older={};newer={};shader.Reset();sampler.Reset();constants.Reset();
    std::lock_guard<std::mutex> lock(bridgeLock);for(auto &s:bridge)s={};
    if(timer){CloseHandle(timer);timer=nullptr;}width=height=0;attempted=false;
}

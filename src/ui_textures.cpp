#include "ui_textures.h"
#include "debug_menu_art.h"
#include "remap_icons.h"
#include "pad_art.h"
#include "effect_filter.h"
#include <d3dcompiler.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
uint64_t fingerprint(const uint8_t *p, size_t bytes, uint64_t seed = 14695981039346656037ull) {
    for (size_t i = 0; i < bytes; ++i) seed = (seed ^ p[i]) * 1099511628211ull;
    return seed;
}

// The short prefix avoids hashing whole world textures when guest VRAM slots are recycled.
using Signature = std::tuple<unsigned, unsigned, unsigned, unsigned, uint64_t>;
// Values are shared with the particle reconstruction shader.
enum class Effect : uint32_t { none, muzzle, smoke, dust, flame, gas, muzzleFace };
struct EffectArt {
    Effect kind = Effect::none;
    unsigned columns = 1, rows = 1;
};
struct Artwork {
    std::string tag;
    UiSprite sprite = UiSprite::other;
    EffectArt effect;
    int face = -1;
};
enum class Pack { ui, particles, meshes };

EffectArt particleArt(const std::string &tag) {
    if (tag == "smok" || tag == "exsm") return {Effect::smoke};
    if (tag == "dust" || tag == "crdu") return {Effect::dust};
    if (tag == "mofl") return {Effect::flame,2,2};
    if (tag == "frbu" || tag == "flth") return {Effect::flame,4,2};
    if (tag == "gfla") return {Effect::gas,2,1};
    return {};
}

Effect meshEffect(const std::string &tag) {
    if (tag == "muz1" || tag == "muz2" || tag == "muz4" || tag == "muz6" ||
        tag == "gaco" || tag == "gacr" || tag == "mkco") return Effect::muzzleFace;
    if (tag == "muz3" || tag == "muz5" || tag == "gac2" || tag == "mkcr") return Effect::muzzle;
    if (tag == "mlco" || tag == "mlfl" || tag == "exfl" || tag == "ftfl") return Effect::flame;
    if (tag == "ftco") return Effect::gas;
    return Effect::none;
}
using Catalog = std::map<Signature, std::map<uint64_t, Artwork>>;
void indexPack(Catalog &catalog, const char *pack, Pack type = Pack::ui) {
    std::ifstream stream(std::string("game/GFX/") + pack + ".xmf", std::ios::binary | std::ios::ate);
    auto size = stream.tellg();
    if (size < 40 || size > 2*1024*1024) return;
    std::vector<uint8_t> b(static_cast<size_t>(size));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char *>(b.data()), size) || memcmp(b.data(), "XMF1", 4)) return;
    auto word = [&](size_t at) { uint32_t v; memcpy(&v, b.data()+at, 4); return v; };
    const size_t objects = size_t(40) + word(20), materials = objects + word(24);
    const size_t tx = materials + word(28), fx = tx + word(32);
    const unsigned n = word(16);
    if (fx + 4 > b.size() || tx + 4 + size_t(n)*16 > fx ||
        memcmp(b.data()+tx, "TXMF", 4) || memcmp(b.data()+fx, "FXMF", 4)) return;
    // The mesh packs label every texture "xxxx". Follow the named mesh's
    // triangle groups to their materials, since the boss packs reorder both.
    std::vector<Artwork> meshArt;
    if (type == Pack::meshes) {
        if (objects + 4 + size_t(word(8))*76 > materials || materials + 4 > tx ||
            memcmp(b.data()+objects,"OXMF",4) || memcmp(b.data()+materials,"RXMF",4)) return;
        meshArt.resize(n);
        for (unsigned i=0; i<word(8); ++i) {
            size_t object=objects+4+size_t(i)*76;
            std::string name(reinterpret_cast<const char *>(b.data()+object+32),4);
            Effect kind=meshEffect(name);
            bool leaf=name=="leaf" || name=="mple";
            if (kind==Effect::none && !leaf) continue;
            size_t groups=objects+word(object);
            unsigned count=word(object+4)&0xffff;
            if (groups+size_t(count)*76>materials) continue;
            for (unsigned j=0; j<count; ++j) {
                size_t mat=materials+word(groups+size_t(j)*76+24);
                if (mat+12>tx) continue;
                unsigned ref=word(mat+8);
                if (ref<4 || (ref-4)%16 || (ref-4)/16>=n) continue;
                meshArt[(ref-4)/16]={name,leaf?UiSprite::autumnLeaf:UiSprite::other,{kind}};
            }
        }
    }
    for (unsigned i = 0; i < n; ++i) {
        size_t entry = tx + 4 + 16*i, desc = tx + word(entry+4);
        if (desc+20 > fx) continue;
        std::string tag(reinterpret_cast<const char *>(b.data()+entry+12), 4);
        Artwork art{tag};
        if (type == Pack::meshes) art = meshArt[i];
        if (type == Pack::particles) art.effect = particleArt(tag);
        if (type != Pack::ui && art.effect.kind == Effect::none && art.sprite!=UiSprite::autumnLeaf) continue;
        unsigned fmt = word(desc+12), color = (fmt >> 8) & 127;
        unsigned w = 1u << ((fmt >> 20) & 15), h = 1u << ((fmt >> 24) & 15);
        const uint8_t *palette = nullptr;
        unsigned bytes;
        if (color == 0x1e) { // Linear XRGB splash. The descriptor stores pitch and actual dimensions.
            unsigned layout = word(desc+16);
            w = 1 + (layout & 4095); h = 1 + ((layout >> 12) & 4095);
            bytes = 64 * (1 + (layout >> 24)) * h;
        } else if (w <= 512 && h <= 512) {
            if (color == 0xb) {
                size_t pd = tx + word(entry+8);
                if (pd+8 > fx) continue;
                size_t pos = fx + word(pd+4);
                if (pos+1024 > b.size()) continue;
                palette = b.data()+pos;
                bytes = w*h;
            } else if (color == 6) bytes = w*h*4;
            else if (color == 12 || color == 14 || color == 15)
                bytes = ((w+3)/4)*((h+3)/4)*(color == 12 ? 8 : 16);
            else continue;
        } else continue;
        const size_t pos = fx+word(desc+4);
        if ((w <= 8 && h <= 8) || w > 1024 || h > 1024 || bytes < 16 || pos+bytes > b.size()) continue;
        const uint8_t *raw = b.data()+pos;
        uint64_t hash = fingerprint(raw, bytes);
        if (palette) hash = fingerprint(palette, 1024, hash);
        if (!strcmp(pack,"FONTS") && w==32 && h==32) {
            art.face=tag=="cros" ? 0 : tag=="circ" ? 1 : tag=="squr" ? 2 : tag=="tria" ? 3 : -1;
        }
        if (!strcmp(pack,"FONTS") && tag=="futr") art.sprite = UiSprite::lettering;
        else if (!strcmp(pack,"FE_GALRY") && (tag=="brd1" || tag=="brd2" || tag=="brd3" || tag=="brd4"))
            art.sprite = UiSprite::galleryFrame;
        else if (!strcmp(pack,"FE_GALRY") && tag=="logo") art.sprite = UiSprite::galleryLogo;
        else if (tag == "fogm") art.sprite = UiSprite::fog;
        // Inventory frames, interaction prompts and spell effects have their own centers.
        else if ((!strcmp(pack,"HUD_ALL") || !strcmp(pack,"HUD2D")) &&
                 tag.compare(0,2,"fr") && tag != "read" && tag != "talk" && tag != "usee")
            art.sprite = UiSprite::hud;
        else if (type==Pack::ui && (!strcmp(pack,"FONTS") || !strcmp(pack,"FNSGFX") ||
                 !strcmp(pack,"HUD_ALL") || !strcmp(pack,"HUD2D")))
            art.sprite = UiSprite::overlay;
        catalog[{w,h,color,bytes,fingerprint(raw,16)}].emplace(hash,std::move(art));
    }
}

const Catalog &artwork() {
    static const auto catalog = [] {
        Catalog result;
        for (auto pack : {"LGL","FESYMBOL","FESYMBOL2","FE_GALRY","FNSGFX","FONTS",
                          "HUD_ALL","HUD2D","SPELLGFX"}) indexPack(result,pack);
        for (auto pack : {"2DEFFECT","Boss2D"}) indexPack(result,pack,Pack::particles);
        for (auto pack : {"SFX","BossSFX"}) indexPack(result,pack,Pack::meshes);
        return result;
    }();
    return catalog;
}

void makeRemapAtlas(ID3D11Device *device, ID3D11DeviceContext *context, const uint8_t *stick,
                    const uint8_t *palette, ComPtr<ID3D11ShaderResourceView> &view, bool ps) {
    std::vector<uint32_t> pixels(REMAP_ATLAS_SIDE*REMAP_ATLAS_SIDE);
    if (!build_remap_icons(pixels.data(),stick,palette,ps)) return;
    D3D11_TEXTURE2D_DESC d{};
    d.Width=d.Height=REMAP_ATLAS_SIDE;
    d.ArraySize=d.SampleDesc.Count=1;
    d.MipLevels=3; // Each symbol still has its own gutter at the smallest mip.
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    d.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&d,nullptr,&tex)) ||
        FAILED(device->CreateShaderResourceView(tex.Get(),nullptr,&view))) return;
    context->UpdateSubresource(tex.Get(),0,nullptr,pixels.data(),REMAP_ATLAS_SIDE*sizeof(uint32_t),0);
    context->GenerateMips(view.Get());
}

// Cubic reconstruction in associated alpha keeps the contour of each sprite clean.
// Clamp at the four nearest texels to avoid ringing on lettering and alpha cutouts.
constexpr char shaderSource[] = R"(
Texture2D<float4> src : register(t0);
RWTexture2D<float4> dst : register(u0);
float4 weights(float t) {
    float t2=t*t, t3=t2*t;
    return float4(-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3);
}
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint w,h;
    src.GetDimensions(w,h);
    if (any(id.xy >= uint2(w,h)*UI_SCALE)) return;
    float2 p=(float2(id.xy)+.5)/UI_SCALE-.5;
    int2 base=(int2)floor(p);
    float4 wx=weights(frac(p.x)), wy=weights(frac(p.y));
    float4 accum=0, lo=1, hi=0;
    float3 straight=0;
    [unroll] for (int y=0; y<4; ++y) {
        [unroll] for (int x=0; x<4; ++x) {
            int2 pos=clamp(base+int2(x-1,y-1),int2(0,0),int2(w-1,h-1));
            float4 c=src.Load(int3(pos,0));
            float weight=wx[x]*wy[y];
            straight+=weight*c.rgb;
            accum+=weight*float4(c.rgb*c.a,c.a);
            if ((x==1 || x==2) && (y==1 || y==2)) { lo=min(lo,c); hi=max(hi,c); }
        }
    }
    float3 rgb=accum.a > .004 ? accum.rgb/max(.004,accum.a) : straight;
    float4 pixel=clamp(float4(rgb,accum.a),lo,hi);
#if UI_SCALE == 8
    // The DXT5 font stores ink coverage in both RGB and alpha. Narrow its
    // soft edge while retaining thin strokes and punctuation.
    float ink=pixel.a;
    pixel.a=lerp(ink,smoothstep(.10,.88,ink),.68);
    pixel.rgb=lerp(pixel.rgb,max(pixel.rgb,sqrt(ink)),.65);
#endif
    dst[id.xy]=pixel;
})";
ComPtr<ID3D11ComputeShader> compileFilter(ID3D11Device *device, const char *scale) {
    ComPtr<ID3DBlob> code, error;
    ComPtr<ID3D11ComputeShader> shader;
    const D3D_SHADER_MACRO defines[] = {{"UI_SCALE", scale}, {nullptr, nullptr}};
    const char *source = scale ? shaderSource : effectFilterSource;
    if (SUCCEEDED(D3DCompile(source,strlen(source),nullptr,scale ? defines : nullptr,nullptr,
                             "main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error)))
        device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader);
    else if (error) fprintf(stderr,"[D3D11] %s filter: %s\n",scale ? "UI" : "Particle",static_cast<char *>(error->GetBufferPointer()));
    return shader;
}
}

ID3D11ComputeShader *game_particle_filter(ID3D11Device *device) {
    static const auto filter=compileFilter(device,nullptr);
    return filter.Get();
}

unsigned upscale_game_texture(ID3D11Device *device, ID3D11DeviceContext *context,
                        unsigned width, unsigned height, unsigned color, unsigned mipLevels,
                        const uint8_t *pixels, unsigned bytes, const uint8_t *palette, bool enhanced, bool &switchable, UiSprite &sprite,
                        ComPtr<ID3D11ShaderResourceView> &view, ComPtr<ID3D11ShaderResourceView> &remapIcons,
                        bool ps, bool &controllerArt) {
    if (bytes < 16 || width > 1024 || height > 1024) return 0;
    const auto &catalog = artwork();
    auto group = catalog.find({width,height,color,bytes,fingerprint(pixels,16)});
    if (group == catalog.end()) return 0;
    uint64_t hash = fingerprint(pixels,bytes);
    if (palette) hash = fingerprint(palette,1024,hash);
    auto match = group->second.find(hash);
    if (match == group->second.end()) return 0;
    sprite = match->second.sprite;
    if (sprite == UiSprite::fog || sprite == UiSprite::autumnLeaf) return 0;
    const auto &tag=match->second.tag;
    if (tag=="stic" && width==64 && height==64 && palette) {
        controllerArt=true;
        makeRemapAtlas(device,context,pixels,palette,remapIcons,ps);
    }
    // FONTS stores each face as its own 32px texture. FNSGFX also has a
    // "squr" tag, so match the disc font pack, not the tag alone.
    if (match->second.face>=0) {
        controllerArt=true;
        if (ps) {
            constexpr unsigned side=pad_art::side;
            std::vector<uint32_t> data(side*side);
            pad_art::face(data.data(),match->second.face);
            D3D11_TEXTURE2D_DESC d{};
            d.Width=d.Height=side; d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
            d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
            d.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
            ComPtr<ID3D11Texture2D> tex;
            ComPtr<ID3D11ShaderResourceView> icon;
            if (SUCCEEDED(device->CreateTexture2D(&d,nullptr,&tex)) &&
                SUCCEEDED(device->CreateShaderResourceView(tex.Get(),nullptr,&icon))) {
                context->UpdateSubresource(tex.Get(),0,nullptr,data.data(),side*sizeof(uint32_t),0);
                context->GenerateMips(icon.Get());
                view.Swap(icon);
                return 2;
            }
        }
    }
    switchable = true;
    if (!enhanced) return 0;
    const EffectArt &effect = match->second.effect;
    const bool isEffect = effect.kind != Effect::none;
    const bool isFont = match->second.tag == "futr";
    unsigned addedMips = isFont ? 3 : 2;
    ID3D11ComputeShader *shader;
    ID3D11Buffer *parameters = nullptr;
    if (isEffect) {
        static const auto buffer = [](ID3D11Device *d) {
            ComPtr<ID3D11Buffer> result;
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth=16; desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            d->CreateBuffer(&desc,nullptr,&result);
            return result;
        }(device);
        shader = game_particle_filter(device);
        parameters = buffer.Get();
        if (!parameters) return 0;
        // Preserve close-up detail without expanding the large flipbooks to 2K.
        if (width >= 256 || height >= 256) addedMips = 1;
    } else if (isFont) {
        static const auto filter = compileFilter(device,"8");
        shader = filter.Get();
    } else {
        static const auto filter = compileFilter(device,"4");
        shader = filter.Get();
    }
    if (!shader) return 0;

    D3D11_TEXTURE2D_DESC d{};
    d.Width = width << addedMips; d.Height = height << addedMips;
    d.ArraySize = d.SampleDesc.Count = 1;
    d.MipLevels = mipLevels+addedMips;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11UnorderedAccessView> output;
    ComPtr<ID3D11ShaderResourceView> enlarged;
    if (FAILED(device->CreateTexture2D(&d,nullptr,&texture)) ||
        FAILED(device->CreateUnorderedAccessView(texture.Get(),nullptr,&output)) ||
        FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&enlarged))) return 0;
    if (parameters) {
        const uint32_t settings[] = {uint32_t(effect.kind),effect.columns,effect.rows,1u<<addedMips};
        context->UpdateSubresource(parameters,0,nullptr,settings,0,0);
        context->CSSetConstantBuffers(0,1,&parameters);
    }
    context->CSSetShader(shader,nullptr,0);
    context->CSSetShaderResources(0,1,view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
    context->Dispatch((d.Width+7)/8,(d.Height+7)/8,1);
    ID3D11ShaderResourceView *noInput = nullptr;
    ID3D11UnorderedAccessView *noOutput = nullptr;
    context->CSSetUnorderedAccessViews(0,1,&noOutput,nullptr);
    context->CSSetShaderResources(0,1,&noInput);
    context->CSSetShader(nullptr,nullptr,0);
    if (parameters) {
        ID3D11Buffer *empty = nullptr;
        context->CSSetConstantBuffers(0,1,&empty);
    }
    context->GenerateMips(enlarged.Get());
    view.Swap(enlarged);
    static const bool trace = getenv("RECOMP_TRACE_UI") != nullptr;
    if (trace) fprintf(stderr,"[%s] %s %ux%u -> %ux%u\n",isEffect ? "FX" : "UI",match->second.tag.c_str(),width,height,d.Width,d.Height);
    return addedMips;
}

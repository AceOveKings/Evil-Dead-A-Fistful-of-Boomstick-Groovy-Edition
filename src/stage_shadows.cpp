#include "stage_shadows.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace {
constexpr unsigned resolution=1024;
using Vec3=std::array<float,3>;
using Vec4=std::array<float,4>;
struct Projection {Vec4 right,up,forward,lens;};
struct Views {std::array<Projection,4> lights; Vec4 raster,strength;};
struct Draw {unsigned layer; float alpha; unsigned comparison,worldSpace;};

float dot(Vec3 a, Vec3 b) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
Vec3 cross(Vec3 a,Vec3 b) {return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
Vec3 unit(Vec3 v) {
    float inv=1/std::sqrt(dot(v,v));
    return {v[0]*inv,v[1]*inv,v[2]*inv};
}
Vec4 axis(Vec3 dir,Vec3 origin,float scale) {
    return {dir[0]*scale,dir[1]*scale,dir[2]*scale,-dot(dir,origin)*scale};
}
Views makeViews(unsigned width,unsigned height) {
    const auto lights=stage_shadow_lights();
    Views result{};
    result.raster={float(width),float(height),1.f/resolution,float(1+lights.count)};
    auto toLight=unit(lights.direction);
    Vec3 forward={-toLight[0],-toLight[1],-toLight[2]};
    Vec3 right=unit(cross({0,1,0},forward)),up=cross(forward,right);
    const float radius=lights.keyExtent;
    constexpr float range=440.f;
    auto &key=result.lights[0];
    key.right=axis(right,lights.focus,1/radius);
    key.up=axis(up,lights.focus,1/radius);
    // The volume has a generous margin. Move it in whole groups of texels,
    // including along the light axis, so footsteps reuse the baked depth.
    constexpr float stepXY=2.f*32.f/resolution, stepZ=8.f;
    for (auto a:{&key.right,&key.up}) (*a)[3]=std::round((*a)[3]/stepXY)*stepXY;
    key.forward=axis(forward,lights.focus,1);
    key.forward[3]=std::round(key.forward[3]/stepZ)*stepZ+.5f*range;
    key.lens={0,0,range,0};
    for (unsigned i=0;i<lights.count;++i) {
        const auto &lamp=lights.fixtures[i];
        auto &v=result.lights[i+1];
        v.right=axis({1,0,0},lamp.position,.30f);
        v.up=axis({0,0,1},lamp.position,.30f);
        v.forward=axis({0,-1,0},lamp.position,1);
        v.lens={1,1.20f,lamp.radius,float(lamp.id)};
        result.strength[i+1]=lamp.strength;
    }
    return result;
}

uint32_t word(const uint8_t *bytes,unsigned offset) {
    uint32_t value;
    std::memcpy(&value,bytes+offset,sizeof value);
    return value;
}
// A cut-out fence or tree must never acquire a solid rectangular shadow.
// Masked materials still use their live alpha-tested geometry in the light pass.
bool opaqueTexture(const uint8_t *data,unsigned bytes,unsigned offset,uint32_t format) {
    const unsigned color=(format>>8)&255;
    if (color==0x07 || color==0x05) return true; // X8R8G8B8, R5G6B5
    if (color!=0x0c) return false;
    const unsigned w=1u<<((format>>20)&15),h=1u<<((format>>24)&15);
    const uint64_t blocks=uint64_t((w+3)/4)*((h+3)/4);
    if (offset>bytes || blocks>(bytes-offset)/8u) return false;
    D3D11_SUBRESOURCE_DATA pixels{data+offset,((w+3)/4)*8,0};
    return opaque_shadow_texture(DXGI_FORMAT_BC1_UNORM,w,h,pixels);
}
bool intersects(const Projection &p,const Vec3 &center,const Vec3 &extent) {
    auto interval=[&](const Vec4 &a) {
        float mid=a[0]*center[0]+a[1]*center[1]+a[2]*center[2]+a[3];
        float half=std::abs(a[0])*extent[0]+std::abs(a[1])*extent[1]+std::abs(a[2])*extent[2];
        return std::pair<float,float>{mid,half};
    };
    auto z=interval(p.forward);
    if (z.first+z.second<p.lens[1] || z.first-z.second>p.lens[2]) return false;
    float w=p.lens[0] ? z.first+z.second : 1.f;
    auto x=interval(p.right),y=interval(p.up);
    return std::abs(x.first)-x.second<=w && std::abs(y.first)-y.second<=w;
}
}

bool opaque_shadow_texture(DXGI_FORMAT format,unsigned width,unsigned height,const D3D11_SUBRESOURCE_DATA &pixels) {
    const auto *base=static_cast<const uint8_t*>(pixels.pSysMem);
    if (format==DXGI_FORMAT_BC1_UNORM) {
        for (unsigned y=0;y<(height+3)/4;++y) {
            const auto *row=base+y*pixels.SysMemPitch;
            for (unsigned x=0;x<(width+3)/4;++x) {
                uint32_t endpoints=word(row,8*x);
                if ((endpoints&65535)>(endpoints>>16)) continue;
                uint32_t selectors=word(row,8*x+4);
                if (selectors&(selectors>>1)&0x55555555u) return false;
            }
        }
        return true;
    }
    if (format!=DXGI_FORMAT_B8G8R8A8_UNORM) return false;
    for (unsigned y=0;y<height;++y) {
        const auto *row=base+y*pixels.SysMemPitch;
        for (unsigned x=0;x<width;++x) if (row[x*4+3]!=255) return false;
    }
    return true;
}

bool StageShadows::initialize(ID3D11Device *device, ID3DBlob *vertexCode, ID3DBlob *cutoutCode) {
    D3D11_INPUT_ELEMENT_DESC elements[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}};
    if (FAILED(device->CreateInputLayout(elements,2,vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),&layout)) ||
        FAILED(device->CreateVertexShader(vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),nullptr,&vertexShader)) ||
        FAILED(device->CreatePixelShader(cutoutCode->GetBufferPointer(),cutoutCode->GetBufferSize(),nullptr,&cutoutShader))) return false;
    D3D11_TEXTURE2D_DESC td{};
    td.Width=td.Height=resolution; td.MipLevels=td.SampleDesc.Count=1; td.ArraySize=UINT(depth.size());
    td.Format=DXGI_FORMAT_R32_TYPELESS; td.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td,nullptr,&liveAtlas)) ||
        FAILED(device->CreateTexture2D(&td,nullptr,&staticAtlas))) return false;
    D3D11_DEPTH_STENCIL_VIEW_DESC dd{}; dd.Format=DXGI_FORMAT_D32_FLOAT; dd.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
    dd.Texture2DArray.ArraySize=1;
    for (unsigned i=0;i<depth.size();++i) {
        dd.Texture2DArray.FirstArraySlice=i;
        if (FAILED(device->CreateDepthStencilView(liveAtlas.Get(),&dd,&depth[i])) ||
            FAILED(device->CreateDepthStencilView(staticAtlas.Get(),&dd,&staticDepth[i]))) return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{}; sd.Format=DXGI_FORMAT_R32_FLOAT; sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    sd.Texture2DArray.ArraySize=td.ArraySize; sd.Texture2DArray.MipLevels=1;
    D3D11_SAMPLER_DESC sampler{}; sampler.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc=D3D11_COMPARISON_LESS_EQUAL; sampler.MaxLOD=0;
    D3D11_RASTERIZER_DESC rs{}; rs.FillMode=D3D11_FILL_SOLID; rs.CullMode=D3D11_CULL_NONE; rs.DepthClipEnable=TRUE;
    D3D11_BUFFER_DESC bd{}; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.ByteWidth=sizeof(Views);
    if (FAILED(device->CreateShaderResourceView(liveAtlas.Get(),&sd,&atlas)) ||
        FAILED(device->CreateSamplerState(&sampler,&filter)) || FAILED(device->CreateRasterizerState(&rs,&rasterizer)) ||
        FAILED(device->CreateBuffer(&bd,nullptr,&views))) return false;
    bd.ByteWidth=sizeof(Draw);
    return SUCCEEDED(device->CreateBuffer(&bd,nullptr,&draw));
}
void StageShadows::collect(unsigned frame,const Nv2aSurface &surface,const Nv2aBatch &batch,
                           ID3D11ShaderResourceView *texture,ID3D11SamplerState *sampler,bool opaqueTexture) {
    if (!draw) return;
    if (frame!=collectedFrame) {
        solid.clear(); cutout.clear(); batches.clear();
        collectedFrame=frame;
    }
    // A verified opaque map stream is already in the static light map. Actors,
    // moving props, and alpha-cut fences retain their live silhouette.
    if (opaqueTexture && scenery && staticStreams.count(batch.position_stream) &&
        stage_caster_source().id==sceneryId) return;
    const auto &r=*batch.state;
    // The retail skinned characters enable standard alpha blending even on their
    // fully opaque clothes. Additive particles and other effect passes do not cast.
    const bool alphaBlend=r.blend_enable && r.blend_src==0x302 && r.blend_dst==0x303;
    if (r.blend_enable && !alphaBlend && !(r.blend_src==1 && !r.blend_dst)) return;
    const bool alphaTest=r.alpha_test_enable && r.alpha_func!=0x207;
    const unsigned func=alphaTest ? r.alpha_func : 0x206, ref=alphaTest ? (r.alpha_ref&255) : 128;
    if (alphaTest && func==0x200) return;
    bool fullyOpaque=opaqueTexture || !texture;
    if ((alphaTest || alphaBlend) && fullyOpaque)
        fullyOpaque=std::all_of(batch.vertices,batch.vertices+batch.count,[](const Nv2aVertex &v){return (v.diffuse>>24)==255;});
    if (fullyOpaque && alphaTest && (func==0x201 || ((func==0x202 || func==0x203) && ref<255) ||
                                     ((func==0x204 || func==0x205) && ref==255))) return;
    const bool masked=(alphaTest || alphaBlend) && !fullyOpaque;
    auto &vertices=masked ? cutout : solid;
    unsigned first=unsigned(vertices.size());
    const float sx=1.f/surface.width,sy=1.f/surface.height;
    const float sz=((surface.format>>4)&15)==1 ? 1.f/65535 : 1.f/16777215;
    for (unsigned i=0;i<batch.count;++i) {
        const auto &v=batch.vertices[i];
        float u=v.texcoord[0][0],t=v.texcoord[0][1],w=v.texcoord[0][3];
        if (masked && w!=0 && w!=1) {u/=w; t/=w;}
        vertices.push_back({v.x*sx,v.y*sy,v.z*sz,u,t,float(v.diffuse>>24)/255});
    }
    if (masked) {
        float threshold=float(ref)/255;
        if (!batches.empty()) {
            auto &prev=batches.back();
            if (prev.texture.Get()==texture && prev.sampler.Get()==sampler && prev.threshold==threshold && prev.comparison==func) {
                prev.count+=batch.count;
                return;
            }
        }
        batches.push_back({first,batch.count,threshold,func,texture,sampler});
    }
}
void StageShadows::prepareScenery(ID3D11Device *device,unsigned frame) {
    const auto src=stage_caster_source();
    if (src.id!=sceneryId) {
        scenery.Reset(); regions.clear(); staticStreams.clear(); bakedValid.fill(false);
        sceneryId=src.id; attempted=~0u;
    }
    if (!src.id || scenery || (attempted!=~0u && frame-attempted<120)) return;
    attempted=frame;
    const auto *data=nv2a_backend_surface_memory(src.base,src.bytes);
    if (!data || src.geometryEnd>src.bytes || src.geometryEnd<144) return;
    // The retail graphics block contains the relocated NV097 vertex streams and
    // indexed triangles for the whole map, including blocks behind the camera.
    std::map<std::pair<int,int>,std::vector<Vertex>> cells;
    std::map<unsigned,bool> opaque;
    std::unordered_set<unsigned> completeStreams,partialStreams;
    std::vector<unsigned> strip;
    unsigned texture=~0u,format=0;
    for (unsigned pc=0;pc+144<=src.geometryEnd;pc+=4) {
        uint32_t cmd=word(data,pc);
        if (cmd==0x81b00) {
            texture=(word(data,pc+4)|0x80000000u)-src.base;
            format=word(data,pc+8);
            continue;
        }
        // Sixteen vertex stream bindings followed by their formats. The
        // original static world format is XYZ + diffuse + UV with a 24-byte stride.
        if (cmd!=0x401720 || word(data,pc+68)!=0x401760 || word(data,pc+72)!=0x1832 ||
            texture<src.geometryEnd || texture>=src.bytes) continue;
        auto known=opaque.find(texture);
        if (known==opaque.end()) {
            unsigned flags=stage_caster_material(texture),role=flags&255;
            bool solidMaterial=(flags&256) && role>=1 && role<=4 && opaqueTexture(data,src.bytes,texture,format);
            known=opaque.emplace(texture,solidMaterial).first;
        }
        if (!known->second) continue;
        const unsigned vb=(word(data,pc+4)|0x80000000u)-src.base;
        if (vb>=src.geometryEnd || src.geometryEnd-vb<24) continue;
        const unsigned limit=(src.geometryEnd-vb)/24;
        unsigned prim=0,at=pc+136;
        strip.clear();
        bool complete=false;
        while (at+8<=src.geometryEnd) {
            uint32_t header=word(data,at);
            unsigned count=(header>>18)&2047,method=header&0x1ffc;
            uint32_t tag=header&0xe0030003u;
            if ((tag && tag!=0x40000000u) || !count || count>(src.geometryEnd-at-4)/4) break;
            if (method==0x17fc && count==1) {
                unsigned type=word(data,at+4);
                if (!type) { complete=true; break; }
                if (type!=6 && type!=5) break;
                prim=type;
            } else if (method==0x1800 || method==0x1808) {
                for (unsigned j=0;j<count;++j) {
                    unsigned v=word(data,at+4+4*j);
                    if (method==0x1800) {strip.push_back(v&65535); strip.push_back(v>>16);}
                    else strip.push_back(v);
                }
            }
            at+=4+4*count;
        }
        if (!complete || !prim || strip.size()<3) continue;
        pc=at+4;
        bool allIncluded=true;
        for (size_t i=2;i<strip.size();i+=(prim==5 ? 3 : 1)) {
            const unsigned indices[]={strip[i-2],strip[i-1],strip[i]};
            if (indices[0]==indices[1] || indices[0]==indices[2] || indices[1]==indices[2]) continue;
            Vertex tri[3]{};
            bool valid=true;
            for (unsigned j=0;j<3;++j) {
                if (indices[j]>=limit) {valid=false; break;}
                unsigned v=vb+24*indices[j];
                std::memcpy(&tri[j],data+v,12);
                if ((word(data,v+12)>>24)<240 || !(std::abs(tri[j].x)<32768 && std::abs(tri[j].y)<32768 &&
                                                   std::abs(tri[j].z)<32768)) {valid=false; break;}
            }
            if (!valid) {allIncluded=false;continue;}
            const float x=(tri[0].x+tri[1].x+tri[2].x)/3,z=(tri[0].z+tri[1].z+tri[2].z)/3;
            if (std::abs(x)<48 && std::abs(z)<48) {allIncluded=false;continue;} // object-local meshes
            auto &cell=cells[{int(std::floor(x/80)),int(std::floor(z/80))}];
            cell.insert(cell.end(),std::begin(tri),std::end(tri));
        }
        (allIncluded ? completeStreams : partialStreams).insert(src.base+vb);
    }
    std::vector<Vertex> all;
    std::vector<Range> spans;
    for (auto &entry:cells) {
        const auto &part=entry.second;
        Vec3 lo={part[0].x,part[0].y,part[0].z},hi=lo;
        for (const auto &v:part) {
            Vec3 xyz={v.x,v.y,v.z};
            for (int j=0;j<3;++j) {lo[j]=std::min(lo[j],xyz[j]); hi[j]=std::max(hi[j],xyz[j]);}
        }
        Range range{unsigned(all.size()),unsigned(part.size())};
        for (int j=0;j<3;++j) {range.center[j]=(lo[j]+hi[j])*.5f; range.extent[j]=(hi[j]-lo[j])*.5f;}
        spans.push_back(range); all.insert(all.end(),part.begin(),part.end());
    }
    if (all.empty()) return;
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=UINT(all.size()*sizeof(Vertex)); desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    desc.Usage=D3D11_USAGE_IMMUTABLE;
    D3D11_SUBRESOURCE_DATA initial{all.data(),0,0};
    if (SUCCEEDED(device->CreateBuffer(&desc,&initial,&scenery))) {
        regions=std::move(spans);
        for (auto vb:partialStreams) completeStreams.erase(vb);
        staticStreams=std::move(completeStreams);
    }
}
void StageShadows::render(ID3D11Device *device,ID3D11DeviceContext *ctx,unsigned frame,unsigned width,unsigned height) {
    if (!draw) return;
    prepareScenery(device,frame);
    Views scene=makeViews(width,height);
    unsigned total=frame==collectedFrame ? unsigned(solid.size()+cutout.size()) : 0;
    if (total>capacity) {
        unsigned next=(total+4095u)&~4095u;
        D3D11_BUFFER_DESC bd{}; bd.ByteWidth=next*sizeof(Vertex); bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        bd.Usage=D3D11_USAGE_DYNAMIC; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        Ptr<ID3D11Buffer> fresh;
        if (SUCCEEDED(device->CreateBuffer(&bd,nullptr,&fresh))) {buffer=fresh; capacity=next;}
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (total && total<=capacity && SUCCEEDED(ctx->Map(buffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) {
        auto *data=static_cast<Vertex*>(mapped.pData);
        if (!solid.empty()) std::memcpy(data,solid.data(),solid.size()*sizeof(Vertex));
        if (!cutout.empty()) std::memcpy(data+solid.size(),cutout.data(),cutout.size()*sizeof(Vertex));
        ctx->Unmap(buffer.Get(),0);
    } else total=0;
    if (!total && !scenery) scene.raster[3]=0;
    ctx->UpdateSubresource(views.Get(),0,nullptr,&scene,0,0);
    ctx->PSSetConstantBuffers(4,1,views.GetAddressOf());
    ID3D11ShaderResourceView *empty=nullptr;
    ctx->PSSetShaderResources(6,1,&empty);
    if (scene.raster[3]>0) {
        ctx->IASetInputLayout(layout.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        unsigned stride=sizeof(Vertex),offset=0;
        ctx->VSSetShader(vertexShader.Get(),nullptr,0);
        bind_stage_shadow_camera(ctx);
        ID3D11Buffer *cbs[]={views.Get(),draw.Get()};
        ctx->VSSetConstantBuffers(4,2,cbs); ctx->PSSetConstantBuffers(5,1,draw.GetAddressOf());
        ctx->OMSetDepthStencilState(nullptr,0);
        ctx->RSSetState(rasterizer.Get());
        D3D11_VIEWPORT viewport={0,0,float(resolution),float(resolution),0,1};
        ctx->RSSetViewports(1,&viewport);
        for (unsigned i=0;i<unsigned(scene.raster[3]);++i) {
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            Draw params{i,0,0,1};
            ctx->PSSetShader(nullptr,nullptr,0);
            static_assert(sizeof(Projection)==sizeof(bakedProjection[i]));
            const auto &proj=scene.lights[i];
            if (scenery && (!bakedValid[i] || std::memcmp(&proj,bakedProjection[i].data(),sizeof proj))) {
                ctx->OMSetRenderTargets(0,nullptr,staticDepth[i].Get());
                ctx->ClearDepthStencilView(staticDepth[i].Get(),D3D11_CLEAR_DEPTH,1.f,0);
                ctx->UpdateSubresource(draw.Get(),0,nullptr,&params,0,0);
                ctx->IASetVertexBuffers(0,1,scenery.GetAddressOf(),&stride,&offset);
                unsigned first=0,count=0;
                for (const auto &r:regions) {
                    if (intersects(proj,r.center,r.extent)) {
                        if (!count) first=r.first;
                        count+=r.count;
                    } else if (count) {ctx->Draw(count,first);count=0;}
                }
                if (count) ctx->Draw(count,first);
                ctx->OMSetRenderTargets(0,nullptr,nullptr);
                std::memcpy(bakedProjection[i].data(),&proj,sizeof proj);bakedValid[i]=true;
            }
            if (scenery) ctx->CopySubresourceRegion(liveAtlas.Get(),i,0,0,0,staticAtlas.Get(),i,nullptr);
            else ctx->ClearDepthStencilView(depth[i].Get(),D3D11_CLEAR_DEPTH,1.f,0);
            ctx->OMSetRenderTargets(0,nullptr,depth[i].Get());
            if (!total) continue;
            params.worldSpace=0;
            ctx->UpdateSubresource(draw.Get(),0,nullptr,&params,0,0);
            ctx->IASetVertexBuffers(0,1,buffer.GetAddressOf(),&stride,&offset);
            if (!solid.empty()) ctx->Draw(unsigned(solid.size()),0);
            ctx->PSSetShader(cutoutShader.Get(),nullptr,0);
            for (const auto &part:batches) {
                params.alpha=part.threshold; params.comparison=part.comparison;
                ctx->UpdateSubresource(draw.Get(),0,nullptr,&params,0,0);
                ctx->PSSetShaderResources(0,1,part.texture.GetAddressOf());
                ctx->PSSetSamplers(0,1,part.sampler.GetAddressOf());
                ctx->Draw(part.count,unsigned(solid.size())+part.first);
            }
        }
        ctx->PSSetShaderResources(0,1,&empty);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
    }
    ctx->PSSetShaderResources(6,1,atlas.GetAddressOf());
    ctx->PSSetSamplers(6,1,filter.GetAddressOf());
}

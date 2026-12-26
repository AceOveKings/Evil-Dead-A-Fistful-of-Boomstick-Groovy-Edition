#pragma once

// Compiled with the gallery's vertex format, material shading and portal clip planes.
constexpr char museumLightingShader[] = R"hlsl(
struct Lamp { float4 origin, forward, across, up; };
cbuffer GalleryLights : register(b2) {
    Lamp lamps[64];
    uint4 lightMask[512]; // 16 x 16 x 4 cells, two 64-lamp masks per register.
    float4 grid;        // First fitting's XZ and centre-to-centre spacing.
    float4 room;        // Floor, ceiling and inverse shadow atlas dimensions in tiles.
    float4 tileXZ;      // Minimum XZ and inverse cell size.
    uint columns, rows, shadowColumns, shadowCount;
};
cbuffer ShadowCamera : register(b0) { Lamp shadowLamp; };
Texture2D<float> shadowAtlas : register(t1);
SamplerComparisonState shadowSampler : register(s1);

int2 nearestFixture(float2 p) {
    return clamp(int2(floor((p-grid.xy)/grid.zw+.5)),int2(0,0),int2(columns-1,rows-1));
}
float2 fixturePosition(int2 index) { return grid.xy+float2(index)*grid.zw; }

float4 shadowMain(ModelVertex v) : SV_POSITION {
    float3 offset=v.pos-shadowLamp.origin.xyz;
    float depth=dot(offset,shadowLamp.forward.xyz);
    return float4(1.15*dot(offset,shadowLamp.across.xyz),1.15*dot(offset,shadowLamp.up.xyz),
                  (depth-1)*(96./95.),depth);
}

float shadowVisibility(uint index,Lamp lamp,float3 delta,float axial,float3 face,bool figure) {
    float2 projected=.5+.575*float2(dot(delta,lamp.across.xyz),-dot(delta,lamp.up.xyz))/axial;
    float2 tile=float2(index%shadowColumns,index/shadowColumns);
    float2 uv=(tile+clamp(projected,.009,.991))*room.zw;
    float incidence=saturate(dot(face,-normalize(delta)));
    float bias=.055+.17*(1-incidence);
    float2 slope=0;
    if (figure) {
        // A sloping receiver spans multiple depths even within a small filter.
        // In light space inverse Z is affine. Compare each tap to the surface
        // under it, leaving only the bilinear footprint to cover with bias.
        float2 normalXY=float2(dot(face,lamp.across.xyz),-dot(face,lamp.up.xyz));
        float plane=min(-.12,dot(face,delta)/axial);
        slope=clamp(normalXY/(.575*256.*plane),-.04,.04);
        bias=.04+min(.85,axial*(abs(slope.x)+abs(slope.y)));
    }
    float scale=(96./95.)/max(1,axial-bias);
    float depth=96./95.-scale;
    float2 tap=room.zw*(1.15/256.);
    float2 offset=scale*1.15*float2(slope.x+slope.y,slope.x-slope.y);
    return .25*(shadowAtlas.SampleCmpLevelZero(shadowSampler,uv+tap,depth-offset.x)
               +shadowAtlas.SampleCmpLevelZero(shadowSampler,uv-tap,depth+offset.x)
               +shadowAtlas.SampleCmpLevelZero(shadowSampler,uv+float2(tap.x,-tap.y),depth-offset.y)
               +shadowAtlas.SampleCmpLevelZero(shadowSampler,uv+float2(-tap.x,tap.y),depth+offset.y));
}

float4 museumLightMain(Pixel p) : SV_TARGET {
    float3 base=pixelMain(p).rgb;
    float3 pos=eye.xyz-p.toEye,view=normalize(p.toEye);
    float3 face=normalize(cross(ddx(pos),ddy(pos)));
    if (dot(face,view)<0) face=-face;
    bool figure=dot(p.normal,p.normal)>.001;
    float3 n=figure ? normalize(p.normal) : face;
    int2 cell=nearestFixture(pos.xz);
    float3 light=float3(.080,.115,.162)+float3(.038,.058,.086)*saturate(dot(n,float3(.35,.62,.70)));
    const bool crypt=ambience.x>.5;
    if (crypt) light=float3(.044,.061,.088)+float3(.036,.055,.083)*saturate(n.y);
    float3 shine=0;
    if (pos.y>room.y-.14 && n.y<-.97) {
        // One bezel and diffuser per grid position, independent of the number of exhibits.
        float r=length(pos.xz-fixturePosition(cell));
        float aa=clamp(fwidth(r)*.6,.035,.45);
        float bezel=1-smoothstep(1.17-aa,1.17+aa,r);
        float lens=1-smoothstep(.70-aa,.70+aa,r);
        light*=1-.63*bezel;
        if (crypt) {
            float power=all(cell==int2(ambience.zw)) ? ambience.y : 1.;
            shine=power*float3(1,.41,.14)*(1.36*lens+.12*exp2(-r*r*.35)+.018*exp2(-r*r*.035));
        } else {
            shine=float3(1,.83,.64)*(2.9*lens+.105*exp2(-r*r*.32)+.037*exp2(-r*r*.026));
        }
    } else {
        uint2 tile=uint2(clamp((pos.xz-tileXZ.xy)*tileXZ.zw,0.,15.));
        uint slice=(uint)clamp(4*(pos.y-room.x)/(room.y-room.x),0.,3.);
        uint address=slice*256+tile.y*16+tile.x;
        uint4 masks=lightMask[address>>1];
        uint2 candidates=(address&1u)!=0 ? masks.zw : masks.xy;
        [unroll] for (uint bank=0;bank<2;++bank) {
            uint bits=candidates[bank];
            [loop] while (bits) {
                uint index=bank*32+firstbitlow(bits);
                bits &= bits-1;
                Lamp lamp=lamps[index];
                float3 delta=pos-lamp.origin.xyz;
                float d2=dot(delta,delta),reach=saturate(1-d2/(lamp.origin.w*lamp.origin.w));
                if (reach<=0) continue;
                float axial=dot(delta,lamp.forward.xyz);
                float invDist=rsqrt(max(.04,d2));
                bool exhibit=index<shadowCount, aisle=lamp.forward.w>1.5;
                float cone=smoothstep(lamp.across.w,crypt ? .963 : aisle ? .92 : .94,axial*invDist);
                if (cone<=0 || axial<=1) continue;
                float3 toLamp=-delta*invDist;
                float incidence=saturate(dot(n,toLamp));
                float visible=1;
                if (exhibit) {
                    visible=shadowVisibility(index,lamp,delta,axial,face,figure);
                    if (figure) visible=lerp(.26,1.,visible);
                }
                float strength=aisle ? .63 : exhibit ? 3.25 : 2.75;
                float irradiance=cone*reach*reach*strength/(1+d2*(aisle ? .00065 : .00058));
                float3 tint=exhibit ? float3(1,.77,.53) : float3(1,.85,.70);
                if (crypt) {
                    if (all(nearestFixture(lamp.origin.xz)==int2(ambience.zw))) irradiance*=ambience.y;
                    irradiance*=aisle ? .20 : exhibit ? .86 : .37;
                    tint=exhibit ? float3(1,.59,.30) : float3(1,.48,.24);
                }
                light+=tint*irradiance*(.075+.925*incidence)*visible;
                float polish=figure ? .006 : n.y>.92 && pos.y<room.x+.25 ? .095 : .022;
                if (eye.w>0)
                    shine+=tint*polish*pow(saturate(dot(n,normalize(view+toLamp))),42)*incidence*irradiance*visible;
            }
        }
    }
    if (crypt) {
        // Cool bounce on silhouettes and a low warm wash across the brass labels.
        if (p.color.a<.986) shine+=pow(base,2.2)*1.15;
        float h=pos.y-room.x;
        float rim=saturate(.65*n.y-.65*n.x-.35*n.z);
        light+=float3(.04,.13,.18)*rim*smoothstep(1.,6.,h);
        light+=float3(.38,.27,.15)*saturate(1-abs(h-3.2)*.18)*(1-abs(n.y));
    }
    float3 radiance=pow(max(0,base),2.2)*light+shine;
    return float4(pow(saturate(radiance/(1+.21*radiance)),1./2.2),1);
}

float4 museumGlassMain(Pixel p) : SV_TARGET {
    float3 normal=normalize(cross(ddx(p.toEye),ddy(p.toEye))),view=normalize(p.toEye);
    float grazing=1-saturate(abs(dot(view,normal)));
    float3 ray=reflect(-view,normal),pos=eye.xyz-p.toEye;
    float glint=0;
    if (eye.w>0 && ray.y>.04) {
        float2 hit=pos.xz+ray.xz*((room.y-pos.y)/ray.y);
        float2 offset=hit-fixturePosition(nearestFixture(hit));
        glint=exp2(-.23*dot(offset,offset));
    }
    return float4(lerp(p.color.rgb*.78,float3(1,.85,.67),glint),
                  p.color.a+.15*grazing*grazing*grazing+.25*glint);
}
)hlsl";

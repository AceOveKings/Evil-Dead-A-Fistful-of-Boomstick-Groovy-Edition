R"hlsl(
#ifdef STAGE_LIGHTING
Texture2D<float> actorReceiver:register(t7);
struct Marked {float4 color:SV_Target0; float actor:SV_Target1;};
Marked markColor(float4 c){Marked m;m.color=c;m.actor=stageMaterial==10 ? 1.:0.;return m;}
Marked ps_mark_vertex(Fragment p){return markColor(ps_vertex_material(p));}
Marked ps_mark_resolve(Fragment p){return markColor(ps_resolve(p));}
Marked ps_mark_main(Fragment p){return markColor(ps_main(p));}
float3 bright(float2 uv) {
    float3 c=tex0.SampleLevel(samp0,uv,0).rgb;
    float energy=.55*max(c.r,max(c.g,c.b))+.45*luminance(c);
    return c*smoothstep(stageEffects.x-.09,stageEffects.x+.18,energy);
}
float4 ps_stage_highlights(Screen p):SV_TARGET {
    float2 d=fwidth(p.uv)*.27;
    return float4((bright(p.uv-d)+bright(p.uv+d)+bright(p.uv+float2(d.x,-d.y))+bright(p.uv+float2(-d.x,d.y)))*.25,1);
}
float4 blurGlow(float2 uv,float2 axis) {
    float3 glow=tex0.SampleLevel(samp0,uv,0).rgb*.227027;
    glow+=.316216*(tex0.SampleLevel(samp0,uv+axis*1.384615,0).rgb+tex0.SampleLevel(samp0,uv-axis*1.384615,0).rgb);
    glow+=.070270*(tex0.SampleLevel(samp0,uv+axis*3.230769,0).rgb+tex0.SampleLevel(samp0,uv-axis*3.230769,0).rgb);
    return float4(glow,1);
}
float4 ps_stage_blur_x(Screen p):SV_TARGET {return blurGlow(p.uv,float2(ddx(p.uv.x),0)*1.65);}
float4 ps_stage_blur_y(Screen p):SV_TARGET {return blurGlow(p.uv,float2(0,ddy(p.uv.y))*1.65);}

float worldDepth(int2 at) {
    float d=tex1.Load(int3(at,0)).r;
    return d>=.9999999 ? 1.e5 : worldDepthParams.y/max(worldDepthParams.x-d,1.e-6);
}
float3 worldRay(float2 pixel) {
    float2 slopes=pixel*worldRaster.xy+worldRaster.zw;
    return worldForward.xyz+slopes.x*worldRight.xyz+slopes.y*worldUp.xyz;
}
struct ShadowProjection {float4 right,up,forward,lens;};
cbuffer ShadowViews : register(b4) {ShadowProjection shadowLights[4]; float4 shadowRaster,shadowStrength;};
cbuffer ShadowDraw : register(b5) {uint shadowLayer; float cutoutAlpha; uint cutoutFunc,worldSpaceCaster;};
Texture2DArray<float> shadowDepth : register(t6);
SamplerComparisonState shadowFilter : register(s6);

float4 inLight(float3 world,ShadowProjection light) {
    float4 p=float4(world,1);
    float z=dot(light.forward,p);
    float depth=(z-light.lens.y)/(light.lens.z-light.lens.y)*lerp(1,light.lens.z,light.lens.x);
    return float4(dot(light.right,p),dot(light.up,p),depth,lerp(1,z,light.lens.x));
}
struct ShadowVertex {float4 pos:SV_POSITION; float3 coverage:TEXCOORD0;};
ShadowVertex vs_stage_caster(float3 pos:POSITION,float3 coverage:TEXCOORD0) {
    // Reconstruct the submitted pose from the same Xbox projection as the depth buffer.
    // Preserve the sign for triangles crossing the near plane.
    float denom=worldDepthParams.x-pos.z;
    float z=worldDepthParams.y/(abs(denom)<1.e-7 ? (denom<0 ? -1.e-7 : 1.e-7) : denom);
    float3 eye=float3(worldRight.w,worldUp.w,worldForward.w);
    float3 world=worldSpaceCaster ? pos : eye+worldRay(pos.xy*shadowRaster.xy)*z;
    ShadowVertex v; v.pos=inLight(world,shadowLights[shadowLayer]); v.coverage=coverage;
    return v;
}
void ps_stage_cutout(ShadowVertex v) {
    float a=round(tex0.Sample(samp0,v.coverage.xy).a*v.coverage.z*255),ref=round(cutoutAlpha*255);
    if ((cutoutFunc==0x201 && a>=ref) || (cutoutFunc==0x202 && a!=ref) ||
        (cutoutFunc==0x203 && a>ref) || (cutoutFunc==0x204 && a<=ref) ||
        (cutoutFunc==0x205 && a==ref) || (cutoutFunc==0x206 && a<ref)) discard;
}
float blockedByCaster(uint layer,float3 world,float3 normal,float3 toLight,float incidence) {
    ShadowProjection v=shadowLights[layer];
    float clipW=lerp(1,dot(v.forward,float4(world,1)),v.lens.x);
    if (clipW<=0 || incidence<=.015) return 0;
    float footprint=2.*clipW*shadowRaster.z/length(v.right.xyz);
    float3 biased=world+normal*(.045+footprint*(1.9-1.3*incidence))+toLight*.04;
    float4 clipPos=inLight(biased,v);
    float3 ndc=clipPos.xyz/clipPos.w;
    float edge=1.-smoothstep(.83,.995,max(abs(ndc.x),abs(ndc.y)));
    if (edge<=0 || ndc.z<=0 || ndc.z>=1) return 0;
    float2 uv=ndc.xy*float2(.5,-.5)+.5;
    // Filter comparisons inside a single light's depth map. This softens one
    // connected silhouette without moving copies of it across the receiving surface.
    // Each hardware comparison is already bilinear. Four taps cover neighboring
    // texels with a soft edge at a fraction of the cost on lamp-heavy streets.
    float2 d=float2(.88,-.88)*shadowRaster.z;
    float visibility=shadowDepth.SampleCmpLevelZero(shadowFilter,float3(uv+d.xx,layer),ndc.z)
                    +shadowDepth.SampleCmpLevelZero(shadowFilter,float3(uv+d.xy,layer),ndc.z)
                    +shadowDepth.SampleCmpLevelZero(shadowFilter,float3(uv+d.yx,layer),ndc.z)
                    +shadowDepth.SampleCmpLevelZero(shadowFilter,float3(uv+d.yy,layer),ndc.z);
    return edge*(1.-visibility*.25);
}
float depthLabel(float z) {return 1./(1.+z*.015);}
float4 ps_stage_shadows(Screen p):SV_TARGET {
    uint w,h; tex1.GetDimensions(w,h); float2 size=float2(w,h);
    // A reduced shadow pixel can land on a full-resolution texel boundary.
    // Rounding uv +/- 1/size independently can then repeat the center sample
    // or skip a neighbor, drawing vertical stripes across otherwise flat walls.
    int2 last=int2(w,h)-1;
    int2 at=clamp(int2(round(p.uv*size*256.)/256.),int2(0,0),last);
    float z=worldDepth(at);
    if (z>1600 || z<=0 || shadowRaster.w<1) return float4(1,depthLabel(z),0,1);
    float2 pixel=float2(at)+.5;
    float3 origin=worldRay(pixel)*z;
    // Reconstruct from the same texel centers used for depth. At a silhouette
    // prefer the closer depth, and at screen edges use the available side.
    float left=worldDepth(int2(max(at.x-1,0),at.y)), right=worldDepth(int2(min(at.x+1,last.x),at.y));
    float above=worldDepth(int2(at.x,max(at.y-1,0))), below=worldDepth(int2(at.x,min(at.y+1,last.y)));
    bool useLeft=at.x>0 && (at.x==last.x || abs(left-z)<abs(right-z));
    bool useAbove=at.y>0 && (at.y==last.y || abs(above-z)<abs(below-z));
    float3 dx=useLeft ? origin-worldRay(pixel-float2(1,0))*left : worldRay(pixel+float2(1,0))*right-origin;
    float3 dy=useAbove ? origin-worldRay(pixel-float2(0,1))*above : worldRay(pixel+float2(0,1))*below-origin;
    float3 n=cross(dx,dy);
    n*=rsqrt(max(dot(n,n),1.e-12)); n*=dot(n,origin)>0 ? -1 : 1;
    float3 world=origin+float3(worldRight.w,worldUp.w,worldForward.w);
    float3 key=normalize(keyDirection.xyz);
    bool actor=actorReceiver.Load(int3(at,0))>.5;
    float keyFace=actor ? .58 : saturate(dot(n,key)), keyEnergy=(.19+1.6*luminance(keyLight.rgb))*keyFace;
    float lightEnergy=.31+keyEnergy;
    float blocked=keyEnergy*blockedByCaster(0,world,actor?key:n,key,keyFace);
    uint4 ids=lightCells.Load(int3(int2(floor((world.xz-lightGrid.xy)*lightGrid.z)),0));
    [loop] for (int word=0;word<4 && ids[word];++word) {
        uint packed=ids[word];
        [loop] while (packed) {
            uint id=packed&255; packed>>=8;
            StageSource fixture=stageSources[id-1];
            float3 delta=fixture.positionRadius.xyz-world;
            float d2=max(dot(delta,delta),.01);
            if (d2>=fixture.positionRadius.w*fixture.positionRadius.w) continue;
            float3 l=delta*rsqrt(d2);
            float face=actor ? .58 : saturate(dot(n,l));
            float energy=1.25*fixtureFalloff(d2,fixture.positionRadius.w,l.y,fixture.colour.w)*luminance(fixture.colour.rgb)*face;
            lightEnergy+=energy;
            uint layer=id==(uint)shadowLights[1].lens.w ? 1 :
                       id==(uint)shadowLights[2].lens.w ? 2 : id==(uint)shadowLights[3].lens.w ? 3 : 0;
            if (layer && layer<(uint)shadowRaster.w && energy>.002)
                blocked+=shadowStrength[layer]*energy*blockedByCaster(layer,world,actor?l:n,l,face);
        }
    }
    return float4(1.-min(.74,1.27*stageEffects.z)*saturate(blocked/lightEnergy),depthLabel(z),0,1);
}
float4 ps_stage_composite(Screen p):SV_TARGET {
    uint sw,sh; tex2.GetDimensions(sw,sh);
    float2 grid=p.uv*float2(sw,sh)-.5, f=frac(grid);
    int2 cell=int2(floor(grid));
    float3 glow=tex0.SampleLevel(samp0,p.uv,0).rgb*stageEffects.y;
    float2 taps[4];
    float least=1.;
    [unroll] for (int i=0;i<4;++i) {
        int2 at=clamp(cell+int2(i&1,i>>1),int2(0,0),int2(sw,sh)-1);
        taps[i]=tex2.Load(int3(at,0)).rg;
        least=min(least,taps[i].r);
    }
    // Fully lit taps always resolve to 1, including the zero-weight fallback.
    // Only shadowed pixels need the full-resolution depth and edge weights.
    [branch] if (least>=1.) return float4(glow,1.);
    float label=depthLabel(worldDepth(int2(p.pos.xy)));
    float visibility=0,total=0;
    [unroll] for (int y=0;y<2;++y) [unroll] for (int x=0;x<2;++x) {
        float2 s=taps[2*y+x];
        float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y)*exp2(-840.*max(abs(s.g-label)-.004,0));
        visibility+=weight*s.r; total+=weight;
    }
    return float4(glow,total>.0001 ? visibility/total : 1.);
}
#endif
)hlsl"

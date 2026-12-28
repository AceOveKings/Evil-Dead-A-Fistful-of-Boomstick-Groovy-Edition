/* NV2A register-combiner inputs and outputs are the packed words from the
 * title's push buffer. Stage-local constants and the final constants differ. */
static const char level_hlsl[] = R"hlsl(
cbuffer Draw : register(b0) {
    float4 viewport;
    uint4 control; // combiner control, texture program, final RGB, final alpha
    uint4 finalColors; // final C0, final C1, fog, alpha-test comparison
    uint4 limits; // alpha reference, has combiners, has texture, reflection material
    uint4 stages[8]; // RGB inputs, alpha inputs, RGB outputs, alpha outputs
    uint4 factors[8];
    float spriteOriginX; float3 finishView;
    uint stageMaterial,sceneSilver;
};
Texture2D tex0:register(t0), tex1:register(t1), tex2:register(t2), tex3:register(t3);
SamplerState samp0:register(s0), samp1:register(s1), samp2:register(s2), samp3:register(s3);
struct Vertex {float4 pos:POSITION; uint diffuse:COLOR0; uint spec:COLOR1;
    float4 t0:TEXCOORD0; float4 t1:TEXCOORD1; float4 t2:TEXCOORD2; float4 t3:TEXCOORD3; float fog:FOG;};
struct Fragment {float4 pos:SV_POSITION; noperspective float4 diffuse:COLOR0; noperspective float4 spec:COLOR1;
    float4 t0:TEXCOORD0; float4 t1:TEXCOORD1; float4 t2:TEXCOORD2; float4 t3:TEXCOORD3; noperspective float fog:FOG;};
float4 color(uint c) {return float4((c>>16)&255,(c>>8)&255,c&255,c>>24)/255.;}
Fragment vs_main(Vertex v) {
    Fragment o;
    float w = 1.0/v.pos.w;
    o.pos=float4((v.pos.x*viewport.x+spriteOriginX-1)*w,(1-v.pos.y*viewport.y)*w,saturate(v.pos.z*viewport.z)*w,w);
    o.diffuse=color(v.diffuse);
    // The studio floor and set have baked light as low as 12/255. Raise
    // shadow exposure before texture modulation, retaining tint and highlights.
    float peak=max(o.diffuse.r,max(o.diffuse.g,o.diffuse.b));
    o.diffuse.rgb *= 1+viewport.w*(1-peak)*min(1.5,.16/max(peak,.001));
    o.spec=color(v.spec); o.t0=v.t0; o.t1=v.t1; o.t2=v.t2; o.t3=v.t3; o.fog=v.fog; return o;
}
float4 textureStage(uint mode, Texture2D t, SamplerState sampler_,float4 uv) {
    if(mode==0) return float4(0,0,0,1);
    if(mode==4) return uv;
    if(mode==5) {clip(uv);return 0;}
    return t.Sample(sampler_,uv.xy/(uv.w==0?1:uv.w));
}
float3 mapped(float3 x,uint b) {
    switch((b>>5)&7) {
    case 0:return max(x,0);case 1:return 1-saturate(x);case 2:return 2*max(x,0)-1;
    case 3:return 1-2*max(x,0);case 4:return max(x,0)-.5;case 5:return .5-max(x,0);
    case 6:return x;default:return -x;}
}
float3 rgb(float4 r[16],uint b){float4 v=r[b&15];return mapped((b&16)?v.aaa:v.rgb,b);}
float alpha(float4 r[16],uint b){float4 v=r[b&15];return mapped(((b&16)?v.a:v.b).xxx,b).x;}
float3 scaleOut(float3 x, uint fl){switch(fl&56){case 8:x-=.5;break;case 16:x*=2;break;case 24:x=(x-.5)*2;break;case 32:x*=4;break;case 48:x*=.5;break;}return clamp(x,-1,1);}
float4 tested(float4 result) {
    result=saturate(result);uint ref=limits.x,a=(uint)(result.a*255+.5);
    switch(finalColors.w){case 0x200:discard;break;case 0x201:if(a>=ref)discard;break;case 0x202:if(a!=ref)discard;break;
      case 0x203:if(a>ref)discard;break;case 0x204:if(a<=ref)discard;break;case 0x205:if(a==ref)discard;break;case 0x206:if(a<ref)discard;break;}
    return result;
}
)hlsl"
#include "stage_lighting_shader.inc"
R"hlsl(
// Screen-sized particles and street materials use these single-stage programs.
// Compile them separately to avoid allocating the full combiner register file.
cbuffer SceneCamera : register(b1) { float4 cameraRight,cameraUp,cameraFront,projection; };
Texture2D environment : register(t4);
SamplerState environmentSampler : register(s4);
float4 polish(Fragment p,float4 result,float3 albedo) {
    [branch] if (!limits.w) return result;
    if (limits.w>=5 && !sceneSilver) {
        float3 eye=float3((p.pos.x*finishView.x-1)*finishView.z*.7,(1-p.pos.y*finishView.y)*.7,1);
        float3 pos=eye/max(p.pos.w,.000001);
        float3 n=cross(ddx(pos),ddy(pos));
        n*=rsqrt(max(dot(n,n),1.e-20));
        float3 ray=normalize(eye), r=reflect(ray,n);
        float2 uv=p.t0.xy/(p.t0.w==0 ? 1 : p.t0.w);
        float edge=1-saturate(abs(dot(ray,n)));
        if (limits.w==9) {
            // The same Doom atlas also dresses the tunic and hood. Only
            // the plate, brass fastenings and inset palm lenses catch the light.
            float2 a=frac(uv);
            bool brass=a.x>=.5 && a.x<.805 && a.y>.82;
            bool plate=a.x<.5 && a.y>.5;
            bool lens=a.x>=.805 && a.y>.906;
            float band=dot(r,float3(.46,.79,.40));
            float glint=.025+.18*exp2(-8*abs(band-.19))+.30*exp2(-33*abs(band-.23))+.055*edge*edge;
            if (brass || plate) result.rgb+=glint*(brass ? float3(1,.73,.27) : float3(.81,.87,1))*(1-.45*saturate(result.rgb));
            if (lens) result.rgb+=float3(.024,.080,.105);
        } else if (limits.w==8) {
            float2 a=frac(uv);
            bool scalp=(a.x<.17 && a.y<.28) || (a.y>.35 && a.y<.84 && (a.y<.45 || a.x<.23 || a.x>.77));
            float pigment=(1-smoothstep(.24,.41,albedo.r))*(1-smoothstep(.07,.17,albedo.r-albedo.g));
            float sheen=exp2(-9*abs(dot(r,float3(.34,.88,.32))-.38));
            result.rgb+=scalp ? float3(.83,.87,.91)*pigment*(.013+.14*sheen+.035*edge*edge) : 0;
        } else if (limits.w==7) {
            // Jeans are blue, the sling is brown and the tee is white.
            float leather=(1-smoothstep(.23,.44,albedo.g))*(1-smoothstep(.035,.090,abs(albedo.b-albedo.r)));
            float lobe=exp2(-12*abs(dot(r,float3(.34,.88,.32))-.38));
            result.rgb+=float3(.72,.83,1)*leather*(.024+.24*lobe+.085*edge*edge);
        } else {
            bool gold=limits.w==6;
            float mask=gold ? smoothstep(.16,.39,albedo.r-albedo.b)*smoothstep(.10,.28,albedo.g-albedo.b)
                            : smoothstep(.20,.55,albedo.g);
            // The broad studio strip establishes the curved housing. A narrow
            // highlight crosses the brushed guide bar as the wrist turns.
            float ribbon=dot(r,float3(.46,.79,.40))+.18*(uv.y-.5)+.10*(uv.x-.5);
            float broad=exp2(-7*abs(ribbon-.20)), narrow=exp2(-33*abs(ribbon-.24));
            float rim=exp2(-12*abs(dot(r,float3(-.64,.73,.2))+.36));
            float amount=gold ? .035+.35*broad+.45*narrow : .055+.37*broad+.75*narrow+.23*rim+.10*edge*edge;
            result.rgb+=mask*amount*(gold ? float3(1,.84,.44) : float3(.86,.96,1))*(1-.36*saturate(result.rgb));
        }
        return result;
    }
    float mask=1;
    if (limits.w==1) mask=smoothstep(.015,.15,albedo.r-max(albedo.g,albedo.b)); // painted bodywork
    if (limits.w==3) mask=(frac(p.t0.x)<.5)*(1-smoothstep(.05,.17,max(albedo.r,max(albedo.g,albedo.b))-min(albedo.r,min(albedo.g,albedo.b))));
    float3 eye=float3((p.pos.x*projection.x-1)*projection.z,(1-p.pos.y*projection.y)*projection.w,1);
    float3 pos=eye/max(p.pos.w,.000001);
    float3 normal=cross(ddx(pos),ddy(pos));
    normal*=rsqrt(max(dot(normal,normal),1.e-20));
    float3 ray=normalize(eye), bounced=reflect(ray,normal);
    float3 dir=bounced.x*cameraRight.xyz+bounced.y*cameraUp.xyz+bounced.z*cameraFront.xyz;
    float2 uv=float2(.5+atan2(dir.z,dir.x)*.159154943,acos(clamp(dir.y,-1.,1.))*.318309886);
    float3 room=environment.SampleLevel(environmentSampler,uv,0).rgb;
    float grazing=pow(1-saturate(abs(dot(ray,normal))),2);
    if (sceneSilver) {
        // Bright metal shares this atlas with the dark rubber grip and chain recesses.
        float metal=smoothstep(.20,.55,albedo.g);
        float3 silver=room*lerp(.87,1.15,albedo.g);
        float strip=exp2(-30*abs(dot(bounced,float3(.46,.79,.40))-.24));
        silver+=float3(.94,.97,1)*(.065+.24*strip+.10*grazing);
        result.rgb=lerp(result.rgb,silver,metal*(.68+.20*grazing));
        return result;
    }
    if (limits.w==4) {
        // Worn varnish reflects a little light over the grain. A full blend
        // with the coarse environment map made the boards wash out on turns.
        float varnish=.035+.065*grazing;
        result.rgb+=room*varnish*(1-saturate(result.rgb));
        return result;
    }
    float strength=limits.w==2 ? .34 : .19;
    result.rgb=lerp(result.rgb,room,saturate(mask*(strength+.16*grazing)));
    return result;
}
float4 ps_vertex_material(Fragment p):SV_TARGET {
    float4 t=tex0.Sample(samp0,p.t0.xy/(p.t0.w==0?1:p.t0.w));
    return tested(shadeStage(p,polish(p,float4(p.spec.rgb + t.rgb*p.diffuse.rgb,t.a*p.diffuse.a),t.rgb),t.rgb));
}
struct GlyphOutput { float4 color:SV_Target0; float4 ink:SV_Target1; };
GlyphOutput ps_screen_glyph(Fragment p) {
    GlyphOutput o;
    o.color=ps_vertex_material(p);
    o.ink=o.color;
    return o;
}
float4 ps_constant_material(Fragment p):SV_TARGET {
    float4 t=tex0.Sample(samp0,p.t0.xy/(p.t0.w==0?1:p.t0.w))*color(factors[0].x);
    return tested(float4(p.spec.rgb+t.rgb,t.a));
}
float4 ps_solid(Fragment p):SV_TARGET {
    return tested(float4(p.spec.rgb+p.diffuse.rgb,p.diffuse.a));
}
float4 ps_resolve(Fragment p):SV_TARGET {
    float4 t=tex0.Sample(samp0,p.t0.xy/(p.t0.w==0?1:p.t0.w));
    float4 result=float4(t.rgb,p.diffuse.a);
    return tested(shadeStage(p,polish(p,result,t.rgb),t.rgb));
}
float4 ps_main(Fragment p):SV_TARGET {
    float4 r[16]; [unroll] for(int k=0;k<16;k++)r[k]=0;
    r[3]=float4(color(finalColors.z).rgb,p.fog);r[4]=p.diffuse;r[5]=p.spec;
    uint prog=control.y;
    r[8]=textureStage(prog&31,tex0,samp0,p.t0);
    r[9]=textureStage((prog>>5)&31,tex1,samp1,p.t1);
    r[10]=textureStage((prog>>10)&31,tex2,samp2,p.t2);
    r[11]=textureStage((prog>>15)&31,tex3,samp3,p.t3);
    r[12].a=(prog&31)?r[8].a:1;
    float4 result;
    // Common one-stage material, fog sprite, solid colour and resolve.
    uint4 first=stages[0];
    if(limits.y==0) result=p.diffuse*(limits.z?r[8]:float4(1,1,1,1));
    else if(control.x==0x11101 && control.z==14 && control.w==0x1c80 && first.z==0xc0 && first.w==0xc0 &&
            first.x==0xc8c40000 && first.y==0xd8d41010)
        result=float4(p.spec.rgb+r[8].rgb*p.diffuse.rgb,r[8].a*p.diffuse.a);
    else if(control.x==0x11101 && control.z==14 && control.w==0x1c80 && first.z==0xc0 && first.w==0xc0 &&
            first.x==0xc8c10000 && first.y==0xd8d11010) {
        float4 t=r[8]*color(factors[0].x);result=float4(p.spec.rgb+t.rgb,t.a);
    } else if(control.x==1 && control.z==12 && control.w==0x1c80 && first.x==0x08200000 && first.y==0x14200000 &&
              first.z==0xc00 && first.w==0xc00) result=float4(r[8].rgb,p.diffuse.a);
    else {
      [loop] for(uint s=0;s<min(8u,control.x&255);s++){
        uint4 stage=stages[s];uint c=stage.x,a=stage.y,o=stage.z,ao=stage.w;uint f=o>>12,af=ao>>12;
        r[1]=color(factors[(control.x&0x1000)?s:0].x);r[2]=color(factors[(control.x&0x10000)?s:0].y);
        bool mux=(control.x&256)?r[12].a>=.5:((uint)(r[12].a*255)&1)!=0;
        float3 A=rgb(r,c>>24),B=rgb(r,c>>16),C=rgb(r,c>>8),D=rgb(r,c);
        float3 ab=(f&2)?dot(A,B).xxx:A*B, cd=(f&1)?dot(C,D).xxx:C*D;
        float3 sum=scaleOut((f&4)?(mux?cd:ab):ab+cd,f);
        float x=alpha(r,a>>24)*alpha(r,a>>16),y=alpha(r,a>>8)*alpha(r,a);
        float z=scaleOut(((af&4)?(mux?y:x):x+y).xxx,af).x;
        ab=scaleOut(ab,f);cd=scaleOut(cd,f);
        uint k=(o>>4)&15;if(k){r[k].rgb=ab;if(f&128)r[k].a=ab.b;}
        k=o&15;if(k){r[k].rgb=cd;if(f&64)r[k].a=cd.b;}
        k=(o>>8)&15;if(k)r[k].rgb=sum;
        k=(ao>>4)&15;if(k)r[k].a=scaleOut(x.xxx,af).x;
        k=ao&15;if(k)r[k].a=scaleOut(y.xxx,af).x;
        k=(ao>>8)&15;if(k)r[k].a=z;
      }
      result=r[12];
      if(control.z||control.w){
        r[1]=color(finalColors.x);r[2]=color(finalColors.y);
        r[14].rgb=((control.w&64)?1-r[5].rgb:r[5].rgb)+((control.w&32)?1-r[12].rgb:r[12].rgb);
        if(control.w&128)r[14].rgb=saturate(r[14].rgb);
        r[15].rgb=rgb(r,control.w>>24)*rgb(r,control.w>>16);
        float3 A=rgb(r,control.z>>24);
        result=float4(A*rgb(r,control.z>>16)+(1-A)*rgb(r,control.z>>8)+rgb(r,control.z),alpha(r,control.w>>8));
      }
    }
    return tested(shadeStage(p,polish(p,result,r[8].rgb),r[8].rgb));
}
struct Screen { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; };
Screen vs_screen(uint id:SV_VertexID) {
    Screen o; o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1); return o;
}
// Sample the same native pixel centers that the Xbox framebuffer used before presentation.
float4 ps_guest_pixel(Screen p):SV_TARGET {
    uint w,h; tex0.GetDimensions(w,h);
    return tex0.Load(int3(min(uint2(p.uv*float2(w,h)),uint2(w-1,h-1)),0));
}
// The presenter already owns a private pre-HUD copy. Its spare alpha
// channel carries inverse distance, preserving the original framebuffer.
float cameraDepth(int3 at,float2 uv) {
    float d=tex1.Load(at).r;
    float z=d>=.9999999 ? 1.e5 : viewport.y/max(viewport.x-d,1.e-6);
    if (finishView.z>0 && z>finishView.z) {
        float r=length((uv-viewport.zw)*finishView.xy);
        // The transparent edges trail off before the billboard corners.
        z=lerp(finishView.z,z,smoothstep(.85,1.04,r));
    }
    return 40./(40.+z);
}
float4 ps_camera_frame(Screen p):SV_TARGET {
    int3 at=int3(p.pos.xy,0);
    return float4(tex0.Load(at).rgb,cameraDepth(at,p.uv));
}
float4 ps_downsample(Screen p):SV_TARGET {
    uint w,h; tex0.GetDimensions(w,h);
    float2 footprint=fwidth(p.uv);
    if (all(footprint*float2(w,h)<=2.001))
        return tex0.SampleLevel(samp0,p.uv,0);
    float2 d=footprint*.25;
    return .25*(tex0.SampleLevel(samp0,p.uv-d,0)+tex0.SampleLevel(samp0,p.uv+d,0)+
                tex0.SampleLevel(samp0,p.uv+float2(d.x,-d.y),0)+tex0.SampleLevel(samp0,p.uv+float2(-d.x,d.y),0));
}
float4 ps_camera_downsample(Screen p):SV_TARGET {
    uint w,h; tex0.GetDimensions(w,h);
    float4 color=ps_downsample(p);
    // Color is filtered, but reprojection must use the nearest original depth.
    int3 at=int3(int2(p.uv*float2(w,h)),0);
    color.a=cameraDepth(at,(float2(at.xy)+.5)/float2(w,h));
    return color;
}
float luminance(float3 c) { return dot(c,float3(.299,.587,.114)); }
)hlsl"
#include "stage_effects.inc"
R"hlsl(
float4 ps_fxaa(Screen p):SV_TARGET {
    uint w,h; tex0.GetDimensions(w,h); float2 px=1./float2(w,h);
    float2 uv=p.uv;
    float4 mid=tex0.SampleLevel(samp0,uv,0);
    float nw=luminance(tex0.SampleLevel(samp0,uv-px,0).rgb);
    float ne=luminance(tex0.SampleLevel(samp0,uv+float2(px.x,-px.y),0).rgb);
    float sw=luminance(tex0.SampleLevel(samp0,uv+float2(-px.x,px.y),0).rgb);
    float se=luminance(tex0.SampleLevel(samp0,uv+px,0).rgb), m=luminance(mid.rgb);
    float lo=min(m,min(min(nw,ne),min(sw,se))),hi=max(m,max(max(nw,ne),max(sw,se)));
    [branch] if(hi-lo<max(.028,hi*.1)) return mid;
    float2 dir=float2(-((nw+ne)-(sw+se)),(nw+sw)-(ne+se));
    float reduce=max((nw+ne+sw+se)*.03125,.0078125);
    dir=clamp(dir/(min(abs(dir.x),abs(dir.y))+reduce),-8.,8.)*px;
    float3 a=.5*(tex0.SampleLevel(samp0,uv-dir/6,0).rgb+tex0.SampleLevel(samp0,uv+dir/6,0).rgb);
    float3 b=.5*a+.25*(tex0.SampleLevel(samp0,uv-dir*.5,0).rgb+tex0.SampleLevel(samp0,uv+dir*.5,0).rgb);
    float lb=luminance(b); return float4((lb<lo||lb>hi)?a:b,mid.a);
}
float4 ps_world_brightness(Screen p):SV_TARGET {
    float4 color;
    [branch] if (finishView.y>0) color=ps_fxaa(p);
    else color=tex0.Load(int3(p.pos.xy,0));
    // Adjust midtones while preserving black, white and the original alpha.
    return float4(pow(saturate(color.rgb),finishView.x),color.a);
}
)hlsl";

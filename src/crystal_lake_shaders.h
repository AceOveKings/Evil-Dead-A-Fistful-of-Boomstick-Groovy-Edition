#pragma once
static constexpr char crystalLakeShaders[]=R"HLSL(
cbuffer LakeFrame : register(b1) {
    row_major float4x4 worldToClip;
    float4 eyeTime, camRight, camUp, camForward, ashFeet, bossFeet;
};
Texture2D signArt : register(t0);
Texture2D winter : register(t1);
Texture2D baked : register(t2);
Texture2DArray camp : register(t3);
SamplerState signFilter : register(s0);
SamplerState repeatFilter : register(s1);
static const float3 lightDir=float3(-.57,.39,-.72);
static const float3 haze=float3(.492,.592,.68);
struct Mesh {
    float3 p:POSITION; float3 n:NORMAL; float2 uv:TEXCOORD0;
    uint material:TEXCOORD1; float4 color:COLOR;
};
struct Fragment {
    float4 p:SV_POSITION; float3 world:TEXCOORD0; float3 n:TEXCOORD1;
    float2 uv:TEXCOORD2; nointerpolation uint mat:TEXCOORD3; float3 tint:COLOR;
};
Fragment sceneryVS(Mesh v) {
    Fragment o;
    o.p=mul(float4(v.p,1),worldToClip);
    o.world=v.p; o.n=v.n; o.uv=v.uv; o.mat=v.material; o.tint=v.color.rgb;
    return o;
}
float3 lightSnow(float3 n,float powder,float detail) {
    float sun=saturate(dot(n,lightDir));
    return lerp(float3(.53,.65,.74),float3(.91,.93,.92),saturate(.36+.73*sun))
           + (powder-.5)*.13+(detail-.5)*.055;
}
float4 tile(float slice,float2 uv) {
    return camp.Sample(repeatFilter,float3(uv,slice));
}
float shore(float2 p) {
    return length((p+float2(52,-143))*float2(.65,1))-204
           +3.3*sin(dot(p,float2(.041,.014)))+2.2*sin(dot(p,float2(.066,-.019)));
}
float3 ice(float2 p,float4 sheet,float4 small,float powder,float detail) {
    float3 v=normalize(eyeTime.xyz-float3(p.x,0,p.y));
    float fresnel=pow(1-saturate(v.y),4);
    float3 body=lerp(float3(.18,.36,.45),float3(.30,.49,.57),sheet.g);
    float3 c=lerp(body,haze,.33*fresnel);
    // Two scales of fractures under the ice. Small fissures disappear below snow.
    float fissure=sheet.r*lerp(.36,.85,small.b)+small.r*.30*smoothstep(.41,.57,sheet.b);
    c+=float3(.35,.46,.48)*fissure;
    c+=(sheet.b-.5)*.095+(detail-.5)*.025;
    float glint=pow(saturate(dot(reflect(-lightDir,float3(0,1,0)),v)),20);
    c+=float3(.44,.43,.34)*glint*(.18+.67*small.g);
    float dune=powder+.22*(small.b-.5)+.12*(detail-.5);
    float drift=smoothstep(.48,.67,dune+.28*smoothstep(-36,7,shore(p)));
    return lerp(c,lightSnow(float3(0,1,0),powder,detail),drift);
}
float contact(float3 p,float4 feet) {
    float2 delta=(p.xz-feet.xz);
    float soft=dot(delta-float2(1.3,1.6),delta-float2(1.3,1.6))*.032;
    float tight=dot(delta,delta)*.16;
    return feet.w*exp(-abs(p.y-feet.y)*.32)*(.16*exp(-soft)+.19*exp(-tight));
}
float4 sceneryPS(Fragment i):SV_TARGET {
    float3 n=normalize(i.n);
    float3 p=i.world;
    float2 xz=p.xz;
    float4 sheet=winter.Sample(repeatFilter,xz/139.f);
    float4 small=winter.Sample(repeatFilter,float2(xz.x*.81-xz.y*.62,xz.x*.62+xz.y*.81)/44.f+float2(.26,.59));
    float4 wind=winter.Sample(repeatFilter,float2(xz.x+.44*xz.y,xz.y*.53)/79.f);
    float4 micro=winter.Sample(repeatFilter,xz/10.7);
    float3 c;
    float2 uvPlane=abs(n.y)>.65 ? xz : float2(abs(n.x)>.6?p.z:p.x,p.y);
    float3 pool=baked.Sample(signFilter,clamp(xz/512.+.5,.002,.998)).rgb;
    float lit=.73+.42*abs(dot(n,lightDir));
    if(i.mat==16) {
        float swell=sin(dot(xz,float2(.72,.24))+eyeTime.w*1.8)*.55
                   +sin(dot(xz,float2(-.31,1.15))-eyeTime.w*1.3)*.45;
        float3 view=normalize(eyeTime.xyz-p);
        c=lerp(float3(.055,.14,.18),haze,.34*pow(1-saturate(view.y),3));
        c+=float3(.08,.13,.15)*smoothstep(.35,.94,swell);
    } else if(i.mat==0 || i.mat==1) {
        c=ice(xz,sheet,small,wind.g,micro.b);
        float coast=smoothstep(-1.,2.5,shore(xz));
        c=lerp(c,lightSnow(n,wind.g,micro.b),coast);
        c*=float3(.88,.91,.98)*(1.-.47*pool.r-.35*pool.b);
        c+=float3(.39,.208,.079)*pool.g;
    } else if(i.mat==3 || i.mat==24 || i.mat==25) {
        float layer=i.mat==3 ? 0. : (i.mat==24 ? 13. : 14.);
        c=tile(layer,i.uv).rgb*i.tint*float3(.80,.84,.91)*lit;
        if(i.mat==25) c=lerp(c,lightSnow(n,wind.g,small.b),smoothstep(.35,.74,small.g)*.75);
    } else if(i.mat==4) {
        float4 foliage=tile(1.,i.uv);
        clip(foliage.a-.23);
        float value=dot(foliage.rgb,float3(.23,.62,.15));
        float frost=smoothstep(.60,.91,value+.3*small.g)*.45;
        c=lerp(foliage.rgb*float3(.55,.69,.8),float3(.65,.76,.84),frost)*i.tint;
    } else if(i.mat==5 || i.mat==10) {
        float3 grit=tile(11.,uvPlane*.17).rgb;
        c=i.mat==10 ? float3(.26,.43,.55)+grit*.29 : grit*float3(.87,.94,1.07);
        c*=lit;
    } else if(i.mat==6) {
        if(n.y<0.)n=-n;
        c=lightSnow(n,small.g,micro.b)*i.tint*(1.-.19*pool.r);
    } else if(i.mat==7) {
        c=lerp(float3(1.,.74,.38),float3(1.,.96,.81),saturate(1.35-length(i.uv-.5)*1.8));
    } else if(i.mat==8) {
        c=tile(15.,uvPlane*.39).rgb*float3(.58,.73,.9)+.38*pow(abs(dot(n,lightDir)),4.);
    } else if(i.mat==9) {
        float3 paint=signArt.Sample(signFilter,i.uv).rgb;
        float grain=tile(12.,i.uv*float2(.93,1.55)).g;
        float lamp=saturate(1.-i.uv.y*1.33);
        c=paint*(.80+.22*lamp+.62*(grain-.5))+float3(.125,.067,.017)*lamp;
    } else if(i.mat==17) {
        float lane=p.z<9. ? min(abs(p.x+44.),abs(p.x-4.)) : abs(p.z-14.5);
        float2 plank=p.z<9. ? p.xz : p.zx;
        float2 boardUV=float2(plank.x/11.+.5,plank.y/6.2);
        float3 timber=tile(3.,boardUV).rgb*float3(.85,.75,.68);
        float scuff=(1.-smoothstep(1.4,5.3,lane));
        float cover=smoothstep(.23,.60,wind.g+.39*(small.b-.5)+.28*(micro.g-.5)-.225*scuff);
        c=lerp(timber,lightSnow(float3(0,1,0),wind.g,micro.b),.15+.82*cover);
        c*=float3(.845,.88,.94)*(1.-.4*pool.r);
        if(abs(n.y)<.5)c*=.84;
    } else if(i.mat==18) {
        float powder=saturate(.23+.62*wind.g+.23*small.b);
        float3 shingles=tile(9.,p.zx*.13).rgb;
        c=lerp(shingles,lightSnow(n,powder,micro.b),smoothstep(.23,.57,powder));
        if(abs(n.y)<.32)c*=float3(.81,.86,.92);
    } else if(i.mat==19) {
        float3 siding=tile(8.,uvPlane*float2(.079,-.194)).rgb;
        c=siding*float3(1.13,.845,.69)*lit+float3(.19,.09,.02)*pool.g;
    } else if(i.mat==20 || i.mat==22) {
        c=tile(i.mat==20?5.:7.,i.uv).rgb*lit+float3(.085,.05,.02)*pool.g;
    } else if(i.mat==21) {
        float3 glass=tile(6.,i.uv).rgb;
        c=glass*float3(1.22,.82,.47)*i.tint;
    } else if(i.mat==28) {
        c=i.tint*(.60+.46*abs(dot(n,lightDir))+.28*(tile(12.,uvPlane*.55).g-.43));
    } else if(i.mat==23) {
        c=tile(10.,uvPlane*float2(.12,.24)).rgb*lit;
    } else if(i.mat==2 || i.mat==26 || i.mat==27) {
        float2 coord=i.mat==26 ? uvPlane.yx*float2(.1,.32) : uvPlane*float2(.11,.21);
        float3 plank=tile(i.mat==26 ? 4. : (i.mat==27 ? 3. : 2.),coord).rgb;
        c=plank*float3(1.,.88,.78)*i.tint*lit+float3(.15,.08,.018)*pool.g;
    } else {
        float ridge=saturate((p.y-28.)/74.+.22*(small.b-.5));
        c=lerp(float3(.145,.229,.275),float3(.56,.63,.68),ridge*.82+small.g*.14);
        c+=(tile(11.,uvPlane*.025).g-.4)*.21;
    }
    if(i.mat==0 || i.mat==1 || i.mat==17 || (i.mat==2 && abs(n.y)>.65))
        c*=1.-max(contact(p,ashFeet),contact(p,bossFeet));
    float dist=length(p-eyeTime.xyz);
    float mist=1-exp(-dist*.00120);
    return float4(lerp(c,haze,mist),1);
}
struct SkyVert {float4 p:SV_POSITION;float2 ndc:TEXCOORD0;};
SkyVert skyVS(uint v:SV_VertexID) {
    SkyVert o;
    o.ndc=float2(v==2?3:-1,v==1?3:-1);
    o.p=float4(o.ndc,.9999999,1);return o;
}
float4 skyPS(SkyVert i):SV_TARGET {
    float3 d=normalize(camForward.xyz+camRight.xyz*(i.ndc.x*camRight.w)+camUp.xyz*(i.ndc.y*camUp.w));
    float t=saturate(d.y);
    float3 c=lerp(haze,float3(.072,.123,.20),pow(t,.62));
    float2 cp=d.xz/max(.11,d.y+.24)*.137;
    float clouds=winter.SampleLevel(repeatFilter,cp,2).g*.76+winter.SampleLevel(repeatFilter,cp*3.45,2).b*.24;
    c=lerp(c,float3(.48,.53,.59),smoothstep(.35,.65,clouds)*(.26+.31*t));
    // Low moon over the cabins. Use the campaign sky texture with a soft halo.
    float2 offset=d.xy-float2(.27,.26);
    float2 disk=clamp(offset/.098+.5,.001,.999);
    float lunar=camp.Sample(repeatFilter,float3(disk,16.)).r;
    float radius=length(offset);
    if(d.z<0.) {
        float glow=.225*exp(-radius*9.);
        float moon=(.42+.38*lunar)*(1.-smoothstep(.045,.048,radius));
        c+=float3(.94,.965,1.)*(glow+moon)*(1.-clouds*.56);
    }
    return float4(c,1);
}
float hash3(float3 p) {
    p=frac(p*float3(.1031,.1030,.0973));
    p+=dot(p,p.yxz+33.33);
    return frac((p.x+p.y)*p.z);
}
struct Flake { float4 p:SV_POSITION;float2 uv:TEXCOORD0;float opacity:TEXCOORD1; };
Flake snowVS(uint vertex:SV_VertexID,uint instance:SV_InstanceID) {
    const float3 stepSize=float3(6.4,5.7,6.4);
    float t=eyeTime.w;
    float3 wind=float3(.78,-2.75,.31)*t;
    float3 cell=floor((eyeTime.xyz-wind)/stepSize)+float3(int(instance%15)-7,int(instance/225)-3,int(instance/15%15)-7);
    float h=hash3(cell);
    float3 p=(cell+float3(h,hash3(cell+19.31),hash3(cell-17.94)))*stepSize+wind;
    p.x+=.35*sin(t*.96+h*20);p.z+=.23*cos(t*.84+cell.z+h*10);
    float2 corner=float2((vertex==1||vertex==2||vertex==4)?1:-1,(vertex==2||vertex==4||vertex==5)?1:-1);
    float dist=length(p-eyeTime.xyz);
    float radius=(.036+.048*h)*(1+.005*dist);
    Flake o;o.uv=corner;
    o.opacity=(.40+.34*h)*saturate((45-dist)/12)*smoothstep(.30,3.1,dist)*smoothstep(.1,2,p.y);
    p+=(camRight.xyz*(corner.x+.17*corner.y)+camUp.xyz*(corner.y*1.12))*radius;
    o.p=mul(float4(p,1),worldToClip);return o;
}
float4 snowPS(Flake i):SV_TARGET {
    float r=dot(i.uv,i.uv);
    return float4(.89,.925,.95,i.opacity*saturate((1-r)*1.7));
}
)HLSL";

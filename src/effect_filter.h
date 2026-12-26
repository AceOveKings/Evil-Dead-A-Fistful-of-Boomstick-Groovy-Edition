#pragma once

// Reconstruct the game's particle art at upload time. The game still owns each
// billboard, muzzle mesh, animation frame, vertex tint and blend equation.
constexpr char effectFilterSource[] = R"(
Texture2D<float4> src : register(t0);
RWTexture2D<float4> dst : register(u0);
cbuffer EffectSettings : register(b0) {
    uint material;
    uint columns;
    uint rows;
    uint scale;
};

float hash(uint2 v) {
    uint h = v.x * 0x9e3779b9u + v.y * 0x85ebca6bu + 0x165667b1u;
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15;
    return float(h >> 8) * (1.0 / 16777216.0);
}
float noise(float2 p) {
    int2 i = (int2)floor(p);
    float2 f = frac(p);
    f = f*f*(3.0-2.0*f);
    return lerp(lerp(hash(i),hash(i+int2(1,0)),f.x),
                lerp(hash(i+int2(0,1)),hash(i+1),f.x),f.y);
}
float4 cubic(float t) {
    float t2=t*t, t3=t2*t;
    return float4(-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3);
}
// Clamp taps inside this frame. Transparent RGB matters for the additive
// passes, while covered edges need alpha-weighted reconstruction.
float4 reconstruct(float2 p, int2 first, int2 last) {
    int2 base=(int2)floor(p);
    float4 wx=cubic(frac(p.x)), wy=cubic(frac(p.y));
    float4 sum=0, lo=1, hi=0;
    float3 associated=0;
    [unroll] for (int y=0;y<4;++y) {
        [unroll] for (int x=0;x<4;++x) {
            int2 pos=clamp(base+int2(x-1,y-1),first,last);
            float4 c=src.Load(int3(pos,0));
            float k=wx[x]*wy[y];
            sum+=k*c;
            associated+=k*c.rgb*c.a;
            if ((x==1 || x==2) && (y==1 || y==2)) { lo=min(lo,c); hi=max(hi,c); }
        }
    }
    float coverage=smoothstep(.01,.12,sum.a);
    sum.rgb=lerp(sum.rgb, associated/max(.002,sum.a),coverage);
    return clamp(sum,lo,hi);
}

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint width,height;
    src.GetDimensions(width,height);
    if (any(id.xy>=uint2(width,height)*scale)) return;
    uint2 cell=uint2(width/columns,height/rows);
    uint2 frame=id.xy/(cell*scale);
    int2 first=(int2)(frame*cell), last=first+(int2)cell-1;
    float2 uv=(float2(id.xy)+.5)/scale;
    float2 local=(uv-first)/cell;
    // Move the fine detail gently through an animated sheet and wrap at its loop.
    float angle=6.2831853*(frame.x+frame.y*columns)/float(columns*rows);
    float2 phase=.27*float2(cos(angle),sin(angle));
    float2 flow=local*4.7+phase;
    float2 curl=float2(noise(flow+3.1),noise(flow+19.7))-.5;
    bool airborne=(material==2 || material==3);
    bool headOn=(material==6);
    bool flash=(material==1 || headOn);
    float2 extent=airborne ? float2(.099,.090) : (flash ? float2(.030,.030) : float2(.057,.034));
    float2 warped=local+curl*extent;
    float4 c=reconstruct(first+warped*cell-.5,first,last);
    float2 grain=warped*(airborne ? float2(7,7) : (flash ? float2(12,12) : float2(12,6)))+phase;
    float bulk=noise(grain+curl*1.7);
    float detail=.68*bulk+.32*noise(grain*2.16+7.3);
    float ridge=smoothstep(.20,.79,detail);
    float luma=dot(c.rgb,float3(.27,.58,.15));
    if (airborne) {
        // Fine curls thin out the rim. Denser lobes scatter a little more light.
        float shade=noise(grain+curl*1.7+float2(.12,.18))-bulk;
        float density=lerp(.61,1.52,ridge)*lerp(.84,1.11,smoothstep(.02,.50,c.a));
        c.a=saturate(c.a*density);
        float3 scatter=(material==3) ? float3(1.05,.98,.90) : float3(.97,.99,1.03);
        c.rgb=saturate(lerp(c.rgb,luma*scatter,.29)*(.94+.12*ridge+.42*shade));
    } else if (flash) {
        float heat=smoothstep(.15,.88,.74*c.a+.26*luma);
        float3 spectrum=lerp(float3(1,.47,.16),float3(1,.97,.87),heat*heat);
        float light=max(c.r,max(c.g,c.b));
        c.rgb=saturate(lerp(c.rgb,light*spectrum,.82)*lerp(.74,1.08,heat));
        c.a=saturate(c.a*lerp(.48,1.11,heat)*lerp(.86,1.14,ridge));
        if (headOn) {
            // Cover the dark pinhole in the frontal burst, leaving the long side jet alone.
            float2 axis=local-.5;
            float core=exp2(-160*dot(axis,axis))*smoothstep(.36,.78,light);
            c.rgb=lerp(c.rgb,float3(1,.98,.88),core*.85);
            c.a=max(c.a,.94*core);
        }
    } else if (material==4) {
        float heat=smoothstep(.12,.85,.54*luma+.46*c.a+.12*(detail-.5));
        float3 spectrum=lerp(float3(1,.40,.105),float3(1,.95,.75),heat);
        c.rgb=saturate(lerp(c.rgb,max(c.r,max(c.g,c.b))*spectrum,.56)*lerp(.88,1.08,heat));
        c.a=saturate(c.a*lerp(.74,1.22,ridge)*lerp(.87,1.06,heat));
    } else {
        // Gas jets and the pilot flame keep their blue cone and native tint.
        c.rgb=saturate(c.rgb*lerp(.87,1.09,ridge));
        c.a=saturate(c.a*lerp(.78,1.17,ridge));
    }
    dst[id.xy]=c;
})";

#pragma once
constexpr char interpolationShader[] = R"hlsl(
Texture2D<float4> oldFull:register(t0), newFull:register(t1), oldWorld:register(t2), newWorld:register(t3);
Texture2D<float4> oldInkLayer:register(t4), newInkLayer:register(t5);
SamplerState linearClamp:register(s0);
struct Motion { float4 x,y,z,subject,travel; };
cbuffer Frame:register(b0){
    float2 lens; float phase,usable;
    float inverseGamma,hasOldInk,hasNewInk,movingCamera;
    Motion forward,reverse;
};
float2 offsetAt(Texture2D<float4> world, Motion move, float2 uv, float t, float2 size) {
    // Read one surface. Filtering a foreground depth with the distant street
    // invents intermediate surfaces and pulls apart the edges of the model.
    int2 at=clamp(int2(uv*size),int2(0,0),int2(size)-1);
    float label=world.Load(int3(at,0)).a;
    float invZ=label/max(40.*(1-label),.25);
    float4 ray=float4((uv-.5)/lens,1,invZ);
    float3 dest=float3(dot(move.x,ray),dot(move.y,ray),dot(move.z,ray));
    // Apply the movement of the followed actor only inside his volume.
    // A walking subject can stay centered while the scenery moves past him.
    float3 delta=ray.xyz/max(invZ,1.e-5)-move.subject.xyz;
    delta.y=max(0,abs(delta.y)-4.5);
    float weight=move.subject.w*(1-smoothstep(13.,40.,dot(delta,delta)));
    dest+=weight*move.travel.xyz*invZ;
    float3 projected=lerp(ray.xyz,dest,t);
    return lens*(projected.xy/max(.5,projected.z)-ray.xy);
}
float2 sourceUV(Texture2D<float4> world,Motion move,float2 uv,float t,float2 size) {
    float2 guess=uv-offsetAt(world,move,uv,t,size);
    float2 corrected=uv-offsetAt(world,move,guess,t,size);
    // If a depth boundary was crossed, validate the correction. For an
    // uncovered strip use the opposite exposure instead of stretching a rim.
    if (any(abs(corrected-guess)*size>1.25)) {
        float2 error=corrected+offsetAt(world,move,corrected,t,size)-uv;
        if (any(abs(error)*size>1.25)) return float2(-1,-1);
    }
    return corrected;
}
struct Input{float4 pos:SV_Position;float2 uv:TEXCOORD0;};
bool inside(float2 p){return all(p>=0)&&all(p<=1);}
float3 displayColor(float3 c){
    c=round(saturate(c)*255.)/255.;
    return inverseGamma==1. ? c : pow(c,inverseGamma);
}
float4 interpolate(Input i):SV_Target{
    float2 uv=i.uv;
    if(usable<.5 || phase>=.9999) return float4(newFull.SampleLevel(linearClamp,uv,0).rgb,1);
    if(phase<=.0001) return float4(oldFull.SampleLevel(linearClamp,uv,0).rgb,1);
    bool useOld=phase<.5;
    float3 hud=useOld ? oldFull.SampleLevel(linearClamp,uv,0).rgb : newFull.SampleLevel(linearClamp,uv,0).rgb;
    if(movingCamera<.5) return float4(hud,1);
    float3 clear=useOld ? oldWorld.SampleLevel(linearClamp,uv,0).rgb : newWorld.SampleLevel(linearClamp,uv,0).rgb;
    float4 ink=0;
    if(useOld && hasOldInk>.5) ink=oldInkLayer.SampleLevel(linearClamp,uv,0);
    else if(!useOld && hasNewInk>.5) ink=newInkLayer.SampleLevel(linearClamp,uv,0);
    // Native text is captured with the same triangles, atlas, opacity and
    // draw order. It remains visible even where its color matches the street.
    float3 fixed=ink.rgb+(1-ink.a)*clear;
    float3 predicted=displayColor(fixed);
    if(any(abs(hud-predicted)>1.5/255.)){
        // Opaque host overlays (e.g. the minimap) can also cover this pixel.
        // Two native 8-bit blends can round differently on a soft glyph edge.
        if(ink.a<=0 || any(hud<displayColor(fixed-2./255.)-1./255.) ||
           any(hud>displayColor(fixed+2./255.)+1./255.)) return float4(hud,1);
    }
    uint width,height;
    oldWorld.GetDimensions(width,height);
    float2 size=float2(width,height);
    float2 sampleAt=useOld ? sourceUV(oldWorld,forward,uv,phase,size)
                           : sourceUV(newWorld,reverse,uv,1.-phase,size);
    if(!inside(sampleAt)) {
        useOld=!useOld;
        sampleAt=useOld ? sourceUV(oldWorld,forward,uv,phase,size)
                        : sourceUV(newWorld,reverse,uv,1.-phase,size);
        if(!inside(sampleAt)) return float4(hud,1);
    }
    // Snap to sampler subtexel precision so a round trip through perspective
    // division still lands on exact texel centers for integer pans.
    sampleAt=round(sampleAt*size*256.)/(size*256.);
    float3 moving=useOld ? oldWorld.SampleLevel(linearClamp,sampleAt,0).rgb
                         : newWorld.SampleLevel(linearClamp,sampleAt,0).rgb;
    return float4(displayColor(ink.rgb+(1-ink.a)*moving),1);
}
)hlsl";

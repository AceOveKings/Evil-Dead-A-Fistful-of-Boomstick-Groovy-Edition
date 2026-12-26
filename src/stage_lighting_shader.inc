R"hlsl(
#ifdef STAGE_LIGHTING
cbuffer WorldCamera : register(b2) { float4 worldRight,worldUp,worldForward,worldRaster,worldDepthParams; };
struct StageSource { float4 positionRadius,colour; };
cbuffer StageSources : register(b3) { StageSource stageSources[255]; float4 ambientLight,keyLight,keyDirection,distanceMist,stageEffects,lightGrid; };
Texture2D<uint4> lightCells : register(t5);

float patchHash(float2 p) {
    float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float wetPatches(float2 p) {
    float2 i=floor(p),f=frac(p);
    f=f*f*(3-2*f);
    return lerp(lerp(patchHash(i),patchHash(i+float2(1,0)),f.x),
                lerp(patchHash(i+float2(0,1)),patchHash(i+1),f.x),f.y);
}

float fixtureFalloff(float d2,float radius,float vertical,float downward) {
    float window=saturate(1.-d2/(radius*radius));
    return window*window*lerp(1.,smoothstep(-.16,.60,vertical),downward)/(1.+.00048*d2);
}

float4 shadeStage(Fragment p,float4 base,float3 textureColour) {
    float2 slopes=p.pos.xy*worldRaster.xy+worldRaster.zw;
    float3 ray=worldForward.xyz+slopes.x*worldRight.xyz+slopes.y*worldUp.xyz;
    float3 toEye=-normalize(ray);
    // Native world programs can choose different homogeneous W scales. The
    // hardware depth is shared by the buildings, skinned actors and props.
    float3 relative=ray*(worldDepthParams.y/max(worldDepthParams.x-p.pos.z,.0001));
    float3 pos=relative+float3(worldRight.w,worldUp.w,worldForward.w);
    float3 n=cross(ddx(relative),ddy(relative));
    n*=rsqrt(max(dot(n,n),1.e-16));
    n*=dot(n,toEye)<0 ? -1 : 1;
    // Animated actors already carry the game's smooth, skinned vertex lighting.
    // Light their textures with a broad fill. A depth derivative is the face
    // normal of one rasterized triangle and would expose the original topology.
    bool actor=stageMaterial==10;
    float sky=actor ? .65 : .23+.77*saturate(n.y*.61+.39);
    float moon=actor ? .40 : saturate(dot(n,keyDirection.xyz));
    float3 shaded=base.rgb*(ambientLight.rgb+sky*ambientLight.w*float3(.36,.67,1)+moon*keyLight.rgb);
    float3 lit=0,shine=0;
    float lens=0,coneProfile=0;
    float wet=0;
    [branch] if ((stageMaterial==2 || stageMaterial==3) && n.y>.66) {
        float grain=dot(textureColour,float3(.24,.55,.21));
        float puddle=wetPatches(pos.xz*.082)*.72+wetPatches(pos.xz*.27)*.28;
        wet=smoothstep(.22,.73,puddle)*saturate(1.15-grain)*(stageMaterial==2 ? 1 : .39);
        shaded*=1-.17*wet;
        shaded+=wet*float3(.014,.025,.045)*pow(1-saturate(dot(n,toEye)),2);
    }
    uint4 packed=lightCells.Load(int3(int2(floor((pos.xz-lightGrid.xy)*lightGrid.z)),0));
    [loop] for (int word=0;word<4 && packed[word]!=0;++word) {
        uint ids=packed[word];
        [loop] while (ids) {
            StageSource lamp=stageSources[(ids&255)-1];
            ids>>=8;
            float3 delta=lamp.positionRadius.xyz-pos;
            float d2=max(dot(delta,delta),.01);
            if (stageMaterial==7 && lamp.colour.w==1 && d2<330) {
                float2 radial=delta.xz*rsqrt(max(dot(delta.xz,delta.xz),.0001));
                coneProfile=max(coneProfile,abs(dot(radial,toEye.xz)));
            }
            if (stageMaterial==4) lens=max(lens,saturate(1-d2*.31));
            if (d2>=lamp.positionRadius.w*lamp.positionRadius.w) continue;
            float3 l=delta*rsqrt(d2);
            float attenuation=fixtureFalloff(d2,lamp.positionRadius.w,l.y,lamp.colour.w);
            float diffuse=actor ? .58 : .11+.89*saturate(dot(n,l));
            lit+=lamp.colour.rgb*attenuation*diffuse;
            [branch] if (wet>0) {
                float3 halfway=l+toEye;
                float nh=saturate(dot(n,halfway)*rsqrt(max(dot(halfway,halfway),.0001)));
                float grazing=1-saturate(dot(n,toEye));
                shine+=lamp.colour.rgb*attenuation*(.22*pow(nh,9)+1.75*pow(nh,58))*
                       (.33+.67*grazing*grazing);
            }
        }
    }
    if (stageMaterial==7) {
        // Feather the sides of the original six-sided beam as well as its painted vertical falloff.
        float veil=smoothstep(.06,.92,coneProfile);
        base.rgb*=float3(1.10,.85,.61)*(.22+.49*veil);
        base.a*=.30+.52*veil;
        return base;
    }
    shaded+=(actor ? base.rgb : .28*base.rgb+.67*textureColour+.024)*lit+shine*wet;
    if (stageMaterial==4) shaded+=float3(.96,.67,.39)*lens;
    if (stageMaterial==5) {
        float neon=saturate((min(textureColour.r,textureColour.b)-textureColour.g*.66-.12)*2.5);
        shaded+=float3(.71,.20,.52)*neon;
    }
    if (stageMaterial==6) {
        float pane=smoothstep(.35,.86,dot(textureColour,float3(.26,.56,.18)));
        shaded+=textureColour*float3(.38,.26,.14)*pane;
    }
    if (stageMaterial==9) shaded+=textureColour*.42*smoothstep(.34,.84,max(textureColour.r,max(textureColour.g,textureColour.b)));
    float air=distanceMist.w*smoothstep(115,620,length(relative));
    base.rgb=lerp(shaded,distanceMist.rgb,air);
    return base;
}
#else
float4 shadeStage(Fragment p,float4 base,float3 textureColour) {return base;}
#endif
)hlsl"

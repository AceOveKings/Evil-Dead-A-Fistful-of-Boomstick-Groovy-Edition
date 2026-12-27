// Shared spell textures (bolt 87 and fork 88). Both passes test the scene's
// depth without writing it. All endpoints are from the current world camera.
namespace {
constexpr char bladeShader[]=R"(
cbuffer Discharge:register(b1) {
    float4 root,midpoint,tip,params; // seconds, aspect, impact intensity, unused
};
Texture2DArray<float4> magic:register(t4);
SamplerState linearClamp:register(s4);
struct Vertex { float4 pos:SV_Position; float2 uv:TEXCOORD0; };
Vertex bladeVS(uint id:SV_VertexID) {
    uint corner=id%6;
    float u=(corner==1 || corner==4 || corner==5)?1:0;
    float v=(corner==2 || corner==3 || corner==5)?1:-1;
    Vertex o;
    if (params.z>0) {
        // Impact. midpoint.xy is the projected radius.
        o.uv=float2(2*u-1,v);
        o.pos=root;
        o.pos.xy+=o.uv*midpoint.xy;
    } else {
        // Follow the curvature of the blade, even in a foreshortened swing.
        u=(u+id/6)/8;
        float4 c=2*midpoint-.5*(root+tip);
        float4 a=lerp(root,c,u),b=lerp(c,tip,u);
        float4 p=lerp(a,b,u);
        float2 scale=float2(params.y,1);
        float2 tangent=(b.xy/b.w-a.xy/a.w)*scale;
        float2 side=float2(-tangent.y,tangent.x)/max(length(tangent),.00001);
        p.xy+=v*side/scale*1.72;
        o.pos=p;
        o.uv=float2(u,v);
    }
    return o;
}
float noise(float i) { return frac(sin(i*7.43+2.8)*4189.6); }
float jag(float x,float seed) {
    float j=floor(x);
    return lerp(noise(j+seed),noise(j+seed+1),frac(x))-.5;
}
float band(float d,float w) { return exp2(-d*d/(w*w)); }
float strand(float u,float d,float width) {
    float4 tile=magic.SampleLevel(linearClamp,float3(u,saturate(.5+d),0),0);
    float core=band(d,width);
    return core+.27*band(d,.115)+tile.a*tile.r*.86*band(d,.32);
}
float4 bladePS(Vertex input):SV_Target {
    float t=params.x,seed=floor(t*15)*7.31;
    float2 uv=input.uv;
    float light,glow;
    if (params.z>0) {
        float r=length(uv);
        float a=atan2(uv.y,uv.x+.00001)*1.114+.5;
        float branch=floor(a);
        float bend=.42*jag(r*9,seed+branch*7)+.17*sin(branch+7*r);
        float d=(frac(a)-.5-bend)*r;
        float4 fork=magic.SampleLevel(linearClamp,float3(saturate(uv*.5+.5),1),0);
        // Both layers reach zero inside the quad, even on a black backdrop.
        float fade=(1-smoothstep(.66,.98,r))*params.z;
        light=(strand(saturate(r),d,.016)+fork.a*fork.r*1.25+band(r,.18))*
              (1-smoothstep(.46+.27*noise(branch),.98,r))*fade;
        glow=band(r,.49)*fade;
    } else {
        float u=uv.x,v=uv.y;
        // Pin the arc to the crossguard and point. Only displacement tapers.
        float envelope=smoothstep(0,.055,u)*(1-smoothstep(.94,1,u));
        float bend=.21*sin(9*u-t*12)+.49*jag(12*u-t*6,seed)+.19*jag(26*u,seed+44);
        float d=v-bend*envelope;
        float width=clamp(fwidth(v)*.65,.022,.083);
        float fork=v+envelope*(.44+.52*jag(15*u,seed+77));
        light=(strand(u,d,width)+.7*strand(1-u,fork,width*.75))*(.90+.22*cos(21*t-9*u));
        // Narrow only the halo at each end so the core still touches the guard.
        glow=band(v,.10+.43*envelope)*(.42+.58*envelope);
        float edge=1-smoothstep(.75,.99,abs(v));
        light*=edge;
        glow*=edge;
    }
    return float4(float3(.49,.78,1)*light+float3(.04,.19,.54)*glow,1);
}
)";
}

void lightning::draw(ID3D11Device *device,ID3D11DeviceContext *ctx,float aspect,
                     const Clip &guard,const Clip &middle,const Clip &tip,float burst) {
    if (guard[3]<=.1f || (burst<=0 && (middle[3]<=.1f || tip[3]<=.1f))) return;
    static ID3D11Device *owner=nullptr;
    static VortexRenderer renderer;
    static bool ready=false;
    if (owner!=device) {
        owner=device;
        renderer=VortexRenderer{};
        ready=renderer.load(device,bladeShader,true) && renderer.lightning;
        if (!ready) std::fprintf(stderr,"[SWORD] Lightning effect unavailable\n");
    }
    if (!ready) return;
    const Clip frame[]={guard,middle,tip,{float(millis()%60000)*.001f,aspect,burst,0}};
    ctx->UpdateSubresource(renderer.constants.Get(),0,nullptr,frame,0,0);
    ctx->VSSetConstantBuffers(1,1,renderer.constants.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,renderer.constants.GetAddressOf());
    ctx->OMSetDepthStencilState(renderer.depth.Get(),0);
    ctx->OMSetBlendState(renderer.blend.Get(),nullptr,~0u);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(renderer.vs.Get(),nullptr,0);
    ctx->PSSetShader(renderer.ps.Get(),nullptr,0);
    ctx->PSSetShaderResources(4,1,renderer.lightning.GetAddressOf());
    ctx->PSSetSamplers(4,1,renderer.sampler.GetAddressOf());
    ctx->Draw(burst>0 ? 6 : 48,0);
    ID3D11ShaderResourceView *none=nullptr;
    ctx->PSSetShaderResources(4,1,&none);
    ID3D11Buffer *nullBuffer=nullptr;
    ctx->VSSetConstantBuffers(1,1,&nullBuffer);
    ctx->PSSetConstantBuffers(1,1,&nullBuffer);
}

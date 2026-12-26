// Pixel-exact regression for the release shader on Direct3D's reference
// software device.
#include "frame_interpolation_shaders.h"
#include "frame_motion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
constexpr int W = 64, H = 32, DX = 8, DY = 4;
using Pixels = std::array<unsigned, W * H>;
static const char vertex[] =
    "struct O{float4 p:SV_POSITION;float2 uv:TEXCOORD0;};"
    "O main(uint i:SV_VertexID){O o;o.uv=float2((i<<1)&2,i&2);"
    "o.p=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);return o;}";
#define CHECK(call)                                                            \
  do {                                                                         \
    HRESULT hr = (call);                                                       \
    if (FAILED(hr)) {                                                          \
      std::printf("Failed at %d, %08lx\n", __LINE__, (unsigned long)hr);       \
      return 1;                                                                \
    }                                                                          \
  } while (false)
int main() {
  ComPtr<ID3D11Device> d;
  ComPtr<ID3D11DeviceContext> c;
  CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                          D3D11_SDK_VERSION, &d, nullptr, &c));
  ComPtr<ID3DBlob> vs, ps, err;
  CHECK(D3DCompile(vertex, sizeof(vertex) - 1, nullptr, nullptr, nullptr,
                   "main", "vs_5_0", 0, 0, &vs, &err));
  CHECK(D3DCompile(interpolationShader, sizeof(interpolationShader) - 1,
                   nullptr, nullptr, nullptr, "interpolate", "ps_5_0", 0, 0,
                   &ps, &err));
  ComPtr<ID3D11VertexShader> v;
  ComPtr<ID3D11PixelShader> p;
  CHECK(d->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(),
                              nullptr, &v));
  CHECK(d->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(),
                             nullptr, &p));
  Pixels data[6]{};
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      const auto pattern = [](int x, int y) {
        return 0xff000000u | ((x * 71 + y * 17) & 255) |
               (((x * 19 + y * 59) & 255) << 8) | (((x ^ y) * 37 & 255) << 16);
      };
      int j = y * W + x;
      data[2][j] = pattern(x, y);
      data[3][j] = (x >= DX && y >= DY) ? pattern(x - DX, y - DY) : 0xffac8211u;
      if (x >= 33 && x < 42 && y >= 12 && y < 22)
        data[3][j] = 0xffaa0055u; // independent actor pose
      for (int k = 0; k < 2; k++) {
        // Opaque strokes equal in color to the stationary background,
        // an opaque black shadow, and a partially faded ivory edge.
        if (y >= 11 && y < 23 && x >= 10+k && x < 30+k) {
          if ((x+y)%5==0) data[4+k][j]=data[2+k][j];
          else if ((x+y)%5==1) data[4+k][j]=0xff000000u;
          else if ((x+y)%5==2) data[4+k][j]=0x80647880u;
        }
      }
    }
  // An 80-unit plane has a 1/3 depth label. Keep opaque glyph coverage intact.
  for (int k=2;k<=3;++k)
    for (auto &pixel:data[k]) pixel=(pixel&0xffffff)|0x55000000u;
  FrameCamera a{};
  a.stage=1; a.v[0]=a.v[5]=a.v[10]=a.v[15]=1; a.fx=1; a.fy=-1;
  FrameCamera b=a;
  b.v[12]=float(DX)*80/W; b.v[13]=-float(DY)*80/H;
  PresentationUniforms settings{};
  if (!cameraMove(settings,a,b)) return 3;
  D3D11_TEXTURE2D_DESC t{};
  t.Width = W;
  t.Height = H;
  t.MipLevels = t.ArraySize = t.SampleDesc.Count = 1;
  t.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11ShaderResourceView> view[6];
  ComPtr<ID3D11Texture2D> sources[6];
  ID3D11ShaderResourceView *views[6];
  for (int i = 0; i < 6; i++) {
    D3D11_SUBRESOURCE_DATA sub{data[i].data(), W * 4, 0};
    CHECK(d->CreateTexture2D(&t, &sub, &sources[i]));
    CHECK(d->CreateShaderResourceView(sources[i].Get(), nullptr, &view[i]));
    views[i] = view[i].Get();
  }
  ComPtr<ID3D11Texture2D> out, read;
  ComPtr<ID3D11RenderTargetView> target;
  t.BindFlags = D3D11_BIND_RENDER_TARGET;
  CHECK(d->CreateTexture2D(&t, nullptr, &out));
  CHECK(d->CreateRenderTargetView(out.Get(), nullptr, &target));
  t.BindFlags = 0;
  t.Usage = D3D11_USAGE_STAGING;
  t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  CHECK(d->CreateTexture2D(&t, nullptr, &read));
  D3D11_SAMPLER_DESC samp{};
  samp.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
  samp.AddressU = samp.AddressV = samp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  ComPtr<ID3D11SamplerState> sampler;
  CHECK(d->CreateSamplerState(&samp, &sampler));
  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = sizeof settings;
  bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  ComPtr<ID3D11Buffer> cb;
  CHECK(d->CreateBuffer(&bd, nullptr, &cb));
  D3D11_VIEWPORT vp{0, 0, float(W), float(H), 0, 1};
  c->RSSetViewports(1, &vp);
  c->VSSetShader(v.Get(), nullptr, 0);
  c->PSSetShader(p.Get(), nullptr, 0);
  c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  c->PSSetSamplers(0, 1, sampler.GetAddressOf());
  c->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
  unsigned checked = 0, mismatches = 0;
  auto hostOverlay=[](int x,int y) { return x>=3 && x<16 && y>=4 && y<14; };
  auto composite=[](unsigned ink,unsigned world,float gamma) {
    unsigned out=0xff000000u;
    for(unsigned shift : {0u,8u,16u}) {
      const int coverage=ink>>24;
      const int linear=std::min(255,int((ink>>shift)&255)+
                (int((world>>shift)&255)*(255-coverage)+127)/255);
      unsigned channel=unsigned(std::lround(255.*std::pow(linear/255.,1./gamma)));
      out|=channel<<shift;
    }
    return out;
  };
  for (float gamma : {1.f,1.5f}) for (int layers : {0,1,2,3}) {
    const int enabled[]={layers&1,(layers>>1)&1};
    c->PSSetShaderResources(0,6,std::array<ID3D11ShaderResourceView *,6>{}.data());
    for(int k=0;k<2;++k){
      for(int y=0;y<H;++y) for(int x=0;x<W;++x){
        int j=y*W+x;
        data[k][j]=hostOverlay(x,y) ? 0xff00ff33u :
          composite(enabled[k]?data[k+4][j]:0,data[k+2][j],gamma);
      }
      c->UpdateSubresource(sources[k].Get(),0,nullptr,data[k].data(),W*4,0);
    }
    c->PSSetShaderResources(0,6,views);
  for (float usable : {0.f, 1.f})
    for (float phase : {0.f, .25f, .5f, .75f, 1.f}) {
      settings.phase=phase; settings.usable=usable; settings.inverseGamma=1.f/gamma;
      settings.oldInk=float(enabled[0]); settings.newInk=float(enabled[1]);
      c->UpdateSubresource(cb.Get(), 0, nullptr, &settings, 0, 0);
      c->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
      c->Draw(3, 0);
      c->OMSetRenderTargets(0, nullptr, nullptr);
      c->CopyResource(read.Get(), out.Get());
      D3D11_MAPPED_SUBRESOURCE m{};
      CHECK(c->Map(read.Get(), 0, D3D11_MAP_READ, 0, &m));
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          int j = y * W + x, oldX = x - int(DX * phase),
              oldY = y - int(DY * phase), newX = oldX + DX, newY = oldY + DY;
          auto inside = [](int x, int y) {
            return x >= 0 && x < W && y >= 0 && y < H;
          };
          unsigned expected = data[1][j];
          if (usable && phase < 1) {
            if (phase == 0)
              expected = data[0][j];
            else {
              int k = phase < .5 ? 0 : 1;
              unsigned ink=enabled[k] ? data[k+4][j] : 0;
              if (hostOverlay(x,y))
                expected = data[k][j];
              else if (inside(oldX, oldY) && (k == 0 || !inside(newX, newY)))
                expected = composite(ink,data[2][oldY * W + oldX],gamma);
              else if (inside(newX, newY))
                expected = composite(ink,data[3][newY * W + newX],gamma);
              else
                expected = data[k][j];
            }
          }
          unsigned actual = ((unsigned *)((char *)m.pData + y * m.RowPitch))[x];
          if (actual != expected) {
            if (mismatches < 3)
              std::printf("Mismatch at %d %d, %.2f, got %08x expected %08x\n",
                          x, y, phase, actual, expected);
            ++mismatches;
          }
          ++checked;
        }
      c->Unmap(read.Get(), 0);
    }
  }
  // Hold the camera on a running actor at Z=20. One tick translates the
  // distant wall by four pixels. The actor should remain exactly centered,
  // including the hand-off between the two exposures.
  FrameCamera start=a;
  start.fx=1.25f;
  start.actor=1;
  start.player[2]=20;
  FrameCamera finish=start;
  finish.v[12]=4;
  finish.player[0]=-4;
  if (!cameraMove(settings,start,finish)) return 4;
  settings.usable=1; settings.inverseGamma=1; settings.oldInk=settings.newInk=0;
  c->PSSetShaderResources(0,6,std::array<ID3D11ShaderResourceView *,6>{}.data());
  auto wall=[](int x) { return 0x55000000u|unsigned((x*85+391)&255)*0x010101u; };
  auto actor=[](int x) { return 0xaa807000u|unsigned(x*3); };
  for (int k=0;k<2;++k) {
    for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
      const bool player=y>=10 && y<26 && x>=21 && x<43;
      const unsigned pixel=player ? actor(x) : wall(x-4*k);
      data[k+2][y*W+x]=pixel;
      data[k][y*W+x]=pixel|0xff000000u;
    }
    for (int index:{k,k+2})
      c->UpdateSubresource(sources[index].Get(),0,nullptr,data[index].data(),W*4,0);
  }
  c->PSSetShaderResources(0,6,views);
  for (int step=1;step<4;++step) {
    settings.phase=step*.25f;
    c->UpdateSubresource(cb.Get(),0,nullptr,&settings,0,0);
    c->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
    c->Draw(3,0);
    c->OMSetRenderTargets(0,nullptr,nullptr);
    c->CopyResource(read.Get(),out.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    CHECK(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
    for (int y:{4,16}) for (int x=24;x<40;++x) {
      const unsigned expected=0xff000000u|(y==4 ? wall(x-step) : actor(x));
      const auto row=reinterpret_cast<const unsigned*>(static_cast<const char*>(m.pData)+y*m.RowPitch);
      if (row[x]!=expected) ++mismatches;
      ++checked;
    }
    c->Unmap(read.Get(),0);
  }
  finish.stage++;
  if (cameraMove(settings,start,finish)) return 5;
  finish=start;
  finish.v[12]=50;
  if (cameraMove(settings,start,finish)) return 6;
  finish=start;
  finish.fx+=.1f;
  if (cameraMove(settings,start,finish)) return 7;
  std::printf("%u pixels, %u mismatches across parallax, camera cuts, moving actors, HUD, exposed edges, "
              "fading screen text and shadows, matching background colors and display gamma.\n",
              checked, mismatches);
  return mismatches ? 2 : 0;
}

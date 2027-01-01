#include "debug_menu_art.h"
#include "remap_icons.h"
#include "keyboard_art.h"
#include "pad_art.h"
#include "controller_input.h"
#include "frontend_settings.h"
#include "pc_bindings.h"
#include "debug_menu.h"
#include "d3d/d3d8_swizzle.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <wincodec.h>
#include <wrl/client.h>
#include <vector>

namespace {
// The retail thumbstick is drawn on an opaque gradient. Keep the cap and
// socket only, using straight BGRA for both the native renderer and notebook.
uint32_t retail_stick_pixel(const uint8_t *indices,const uint8_t *palette,int x,int y,int w,int h) {
    const float u=(x+.5f)/w-.5f, v=(y+.5f)/h;
    const float cap=std::hypot(u/.397f,(v-.34f)/.297f);
    const float socket=std::hypot(u/.432f,(v-.65f)/.32f);
    const unsigned a=unsigned(255*std::max(0.f,std::min(1.f,(1.f-std::min(cap,socket))*w*.4f)));
    const uint8_t *rgb=palette+4*indices[swizzle_offset(x,y,w,h)];
    return (a<<24)|(unsigned(rgb[2])<<16)|(unsigned(rgb[1])<<8)|rgb[0];
}

struct Image {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    int width{}, height{};
    uint32_t *pixels{};
    ~Image() {
        if (previous) SelectObject(dc,previous);
        if (dc) DeleteDC(dc);
        if (bitmap) DeleteObject(bitmap);
    }
    bool allocate(int w, int h) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        bitmap = CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void **>(&pixels),nullptr,0);
        if (!bitmap) return false;
        previous = SelectObject(dc,bitmap); width = w; height = h;
        return true;
    }
    void decode(const uint8_t *data, unsigned format, int w, int h, bool fog) {
        if (!allocate(w,h)) return;
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            uint32_t c;
            d3d8_dxt_decode_texel(data,format,x,y,w,&c);
            unsigned a=c>>24, r=(c>>16)&255, g=(c>>8)&255, b=c&255;
            if (fog) {
                // The original menu multiplies its grayscale fog sprite by green.
                unsigned v = g*a/255;
                pixels[y*w+x] = 0xff000000 | ((3+v/16)<<16) | ((7+v/3)<<8) | (4+v/12);
            } else {
                pixels[y*w+x] = (a<<24) | ((r*a/255)<<16) | ((g*a/255)<<8) | (b*a/255);
            }
        }
    }
    void decodeStick(const uint8_t *indices,const uint8_t *palette,int w,int h) {
        if (!allocate(w,h)) return;
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const uint32_t c=retail_stick_pixel(indices,palette,x,y,w,h);
            const unsigned a=c>>24;
            pixels[y*w+x]=(a<<24)|((((c>>16)&255)*a/255)<<16)|((((c>>8)&255)*a/255)<<8)|((c&255)*a/255);
        }
    }
};

// WIC converts PNG alpha to the premultiplied BGRA expected by GdiAlphaBlend.
void loadPng(Image &title,const wchar_t *path) {
    using Microsoft::WRL::ComPtr;
    HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        UINT w = 0, h = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateDecoderFromFilename(path,nullptr,GENERIC_READ,
                                                         WICDecodeMetadataCacheOnLoad,&decoder)) &&
            SUCCEEDED(decoder->GetFrame(0,&frame)) && SUCCEEDED(frame->GetSize(&w,&h)) &&
            w && h && w<=4096 && h<=1024 && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,
                                            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) {
            std::vector<uint32_t> pixels(size_t(w)*h);
            if (SUCCEEDED(converter->CopyPixels(nullptr,w*4,w*h*4,reinterpret_cast<BYTE *>(pixels.data()))) &&
                title.allocate(static_cast<int>(w),static_cast<int>(h)))
                memcpy(title.pixels,pixels.data(),pixels.size()*sizeof(uint32_t));
        }
    }
    if (SUCCEEDED(apartment)) CoUninitialize();
}

// AlphaBlend uses nearest-neighbor scaling, so enlarge the original sprites once.
bool upscaleArt(const Image &page, Image &hd, unsigned scale) {
    if (!page.pixels) return false;
    using Microsoft::WRL::ComPtr;
    HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if (FAILED(apartment) && apartment!=RPC_E_CHANGED_MODE) return false;
    bool copied=false;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmap> source;
        ComPtr<IWICBitmapScaler> scaled;
        const UINT width=page.width*scale, height=page.height*scale;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateBitmapFromMemory(page.width,page.height,GUID_WICPixelFormat32bppPBGRA,
                        page.width*4,page.width*page.height*4,reinterpret_cast<BYTE *>(page.pixels),&source)) &&
            SUCCEEDED(factory->CreateBitmapScaler(&scaled)) &&
            SUCCEEDED(scaled->Initialize(source.Get(),width,height,WICBitmapInterpolationModeHighQualityCubic)) &&
            hd.allocate(width,height)) {
            copied=SUCCEEDED(scaled->CopyPixels(nullptr,width*4,width*height*4,reinterpret_cast<BYTE *>(hd.pixels)));
        }
    }
    if (SUCCEEDED(apartment)) CoUninitialize();
    return copied;
}
struct FrontendArt {
    std::array<Image,static_cast<size_t>(DebugArt::count)> images;
    decltype(images) enlarged;
    std::array<bool,static_cast<size_t>(DebugArt::count)> attempted{}, available{};
    FrontendArt() {
        load("game/GFX/FESYMBOL.xmf");
        load("game/GFX/FONTS.xmf");
        load("game/GFX/FNSGFX.xmf");
        load("game/GFX/HUD_ALL.xmf");
        load("game/GFX/SPELLGFX.xmf");
    }
    Image psFaces[4];
    const Image &get(DebugArt art, bool enhanced) {
        if (recomp_prompt_style()>=PAD_DS4) {
            int face=art==DebugArt::accept ? 0 : art==DebugArt::cancel ? 1 :
                     art==DebugArt::faceX ? 2 : art==DebugArt::faceY ? 3 : -1;
            if (face>=0) {
                auto &image=psFaces[face];
                if (!image.bitmap && image.allocate(pad_art::side,pad_art::side))
                    pad_art::face(image.pixels,face,true);
                if (image.bitmap) return image;
            }
        }
        const size_t i=static_cast<size_t>(art);
        if (!enhanced) return images[i];
        if (!attempted[i]) {
            attempted[i]=true;
            if (art==DebugArt::wordmark || art==DebugArt::paper) {
                loadPng(enlarged[i],art==DebugArt::wordmark ? L"media/groovy-menu.png" : L"media/dearborn-map-paper.png");
                available[i]=enlarged[i].bitmap != nullptr;
            } else if (art!=DebugArt::fog && images[i].bitmap)
                available[i]=upscaleArt(images[i],enlarged[i],art==DebugArt::notebook ? 8 : 4);
        }
        return available[i] ? enlarged[i] : images[i];
    }
    void load(const char *path) {
        std::ifstream stream(path,std::ios::binary|std::ios::ate);
        auto size = stream.tellg();
        if (size < 40 || size > 1024*1024) return;
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char *>(bytes.data()),size) || memcmp(bytes.data(),"XMF1",4)) return;
        auto word = [&](size_t at) { uint32_t n; memcpy(&n,bytes.data()+at,4); return n; };
        size_t tx = size_t(40) + word(20) + word(24) + word(28);
        size_t fx = tx + word(32);
        uint32_t count = word(16);
        if (fx+4 > bytes.size() || tx+4+uint64_t(count)*16 > fx ||
            memcmp(bytes.data()+tx,"TXMF",4) || memcmp(bytes.data()+fx,"FXMF",4)) return;
        struct Sprite { const char *tag; DebugArt art; };
        constexpr Sprite sprites[] = {
            {"fogm",DebugArt::fog}, {"boom",DebugArt::logo}, {"arrr",DebugArt::cursor},
            {"cros",DebugArt::accept}, {"circ",DebugArt::cancel}, {"page",DebugArt::notebook},
            {"blds",DebugArt::blood}, {"shst",DebugArt::boomstick},
            {"drbr",DebugArt::emptyDrop}, {"drfl",DebugArt::fullDrop},
            {"squr",DebugArt::faceX}, {"tria",DebugArt::faceY}, {"futr",DebugArt::typeface},
            {"spel",DebugArt::spellPaper}, {"spt2",DebugArt::spatter}
        };
        for (unsigned i=0; i<count; ++i) {
            size_t entry = tx+4+i*16, desc = tx+word(entry+4);
            if (desc+20 > fx) continue;
            unsigned fmt=word(desc+12), format=(fmt>>8)&127;
            unsigned w=1u<<((fmt>>20)&15), h=1u<<((fmt>>24)&15);
            unsigned block=d3d8_format_dxt_block_bytes(format);
            size_t pixels=fx+word(desc+4);
            if (format==11 && w==64 && h==64 && !memcmp(bytes.data()+entry+12,"stic",4)) {
                auto &stick=images[static_cast<size_t>(DebugArt::stick)];
                size_t paletteDesc=tx+word(entry+8);
                if (!stick.dc && paletteDesc+8<=fx && pixels+size_t(w)*h<=bytes.size()) {
                    size_t palette=fx+word(paletteDesc+4);
                    if (palette+1024<=bytes.size())
                        stick.decodeStick(bytes.data()+pixels,bytes.data()+palette,w,h);
                }
                continue;
            }
            if (!block || w>512 || h>512 || pixels+((w+3)/4)*((h+3)/4)*block > bytes.size()) continue;
            for (const auto &sprite : sprites) {
                if (sprite.art==DebugArt::spellPaper && (w!=256 || h!=256)) continue;
                auto &image=images[static_cast<size_t>(sprite.art)];
                if (!image.dc && !memcmp(bytes.data()+entry+12,sprite.tag,4))
                    image.decode(bytes.data()+pixels,format,w,h,sprite.art==DebugArt::fog);
            }
        }
    }
};
}

// Give each symbol its own transparent gutter. Filtering and mipmapping can
// then sample outside a silhouette without picking up the next piece of art.
bool build_remap_icons(uint32_t *pixels,const uint8_t *stick,const uint8_t *palette,bool ps) {
    constexpr int cell=REMAP_ICON_CELL, side=REMAP_ATLAS_SIDE;
    Image sheet;
    if (!sheet.allocate(side,side)) return false;
    std::fill_n(sheet.pixels,side*side,0u);
    HGDIOBJ oldBrush=SelectObject(sheet.dc,GetStockObject(DC_BRUSH));
    HGDIOBJ oldPen=SelectObject(sheet.dc,GetStockObject(NULL_PEN));
    HFONT font=CreateFontW(-22,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    HGDIOBJ oldFont=SelectObject(sheet.dc,font);
    SetBkMode(sheet.dc,TRANSPARENT);
    for (int i=REMAP_LB_ICON; i<=REMAP_DPAD_ICON; ++i) {
        const int x=i%REMAP_ICON_COLUMNS*cell, y=i/REMAP_ICON_COLUMNS*cell;
        if (i<=REMAP_RT_ICON) {
            const bool right=i==REMAP_RB_ICON || i==REMAP_RT_ICON;
            const bool trigger=i==REMAP_LT_ICON || i==REMAP_RT_ICON;
            auto at=[&](int u,int v)->POINT { return {x+2*(right ? 32-u : u),y+2*v}; };
            POINT shell[]={at(2,15),at(5,9),at(10,6),at(27,6),at(30,9),at(30,21),
                           at(trigger ? 23 : 27,trigger ? 28 : 24),at(8,trigger ? 26 : 24),at(2,21)};
            POINT face[]={at(4,15),at(7,10),at(11,8),at(26,8),at(28,10),at(28,20),
                          at(trigger ? 22 : 26,trigger ? 25 : 22),at(9,trigger ? 24 : 22),at(4,20)};
            SetDCBrushColor(sheet.dc,RGB(51,48,42)); Polygon(sheet.dc,shell,int(std::size(shell)));
            SetDCBrushColor(sheet.dc,RGB(220,217,196)); Polygon(sheet.dc,face,int(std::size(face)));
            const wchar_t *name=ps ? (trigger ? (right ? L"R2" : L"L2") : (right ? L"R1" : L"L1")) :
                                      (trigger ? (right ? L"RT" : L"LT") : (right ? L"RB" : L"LB"));
            SetTextColor(sheet.dc,RGB(40,38,32));
            RECT box={x+8,y+14,x+56,y+(trigger ? 49 : 46)};
            DrawTextW(sheet.dc,name,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        } else if (i<=REMAP_BACK_ICON) {
            SetDCBrushColor(sheet.dc,RGB(51,48,42)); RoundRect(sheet.dc,x+4,y+14,x+61,y+50,19,19);
            SetDCBrushColor(sheet.dc,RGB(220,217,196)); RoundRect(sheet.dc,x+7,y+17,x+58,y+47,15,15);
            const int tip=i==REMAP_START_ICON ? 43 : 21, rear=64-tip;
            POINT arrow[]={{x+tip,y+32},{x+rear,y+22},{x+rear,y+42}};
            SetDCBrushColor(sheet.dc,RGB(47,44,38));
            if (ps) {
                for (int j : {-1,0,1}) {
                    if (i==REMAP_START_ICON) Rectangle(sheet.dc,x+18,y+30+j*8,x+46,y+34+j*8);
                    else Rectangle(sheet.dc,x+30+j*9,y+21+abs(j)*4,x+34+j*9,y+41-abs(j)*4);
                }
            } else Polygon(sheet.dc,arrow,3);
        } else if (i==REMAP_DPAD_ICON) {
            for (int inset : {0,3}) {
                SetDCBrushColor(sheet.dc,inset ? RGB(236,229,205) : RGB(43,39,32));
                Rectangle(sheet.dc,x+20+inset,y+2+inset,x+45-inset,y+63-inset);
                Rectangle(sheet.dc,x+2+inset,y+20+inset,x+63-inset,y+45-inset);
            }
            SetDCBrushColor(sheet.dc,RGB(47,44,38));
            for (const POINT &d : {POINT{1,0},POINT{0,1},POINT{-1,0},POINT{0,-1}}) {
                POINT tip[3]={{x+32+24*d.x,y+32+24*d.y},
                              {x+32+15*d.x+6*d.y,y+32+15*d.y-6*d.x},
                              {x+32+15*d.x-6*d.y,y+32+15*d.y+6*d.x}};
                Polygon(sheet.dc,tip,3);
            }
        } else {
            auto at=[&](int u,int v)->POINT {
                if (i==REMAP_LEFT_ICON) u=32-u;
                else if (i==REMAP_UP_ICON) { int t=u; u=v; v=32-t; }
                else if (i==REMAP_DOWN_ICON) { int t=u; u=32-v; v=t; }
                return {x+2*u,y+2*v};
            };
            POINT arrow[]={at(3,11),at(18,11),at(18,4),at(29,16),at(18,28),at(18,21),at(3,21)};
            SetDCBrushColor(sheet.dc,RGB(255,255,255)); Polygon(sheet.dc,arrow,int(std::size(arrow)));
        }
    }
    using B=controls::Bind;
    struct Key { unsigned code; const wchar_t *name; B action=B::Count; };
    constexpr Key keys[]={{1,L"Z"},{2,L"X"},{3,L"C"},{4,L"V"},
        {5,L"\u2191"},{6,L"\u2193"},{7,L"\u2190"},{8,L"\u2192"},
        {9,L"F",B::Melee},{11,L"1",B::LeftHand},{12,L"2",B::RightHand},{13,L"Space",B::Block},
        {14,L"Enter"},{15,L"Esc"},{16,L"Backspace"},{24,L"RMB",B::Target},{25,L"Q",B::Cast},
        {26,L"Mouse"},{27,L"LMB",B::Fire},{127,L"E",B::Interact},{128,L"R",B::Inventory}};
    for (const auto &key:keys) {
        const auto code=key.code;
        const int tile=keyboard_tile(code);
        const int x=(tile%REMAP_ICON_COLUMNS)*cell, y=(tile/REMAP_ICON_COLUMNS)*cell;
        const int inset=tile==KEY_ESC_ICON ? 13 : 3;
        const auto name=controls::keyName(recomp_desktop_key(unsigned(key.action)));
        draw_keycap(sheet.dc,name.empty() ? key.name : name.c_str(),x+inset,y+5,x+keyboard_cells(code)*cell-inset,y+cell-6);
    }
    GdiFlush();
    SelectObject(sheet.dc,oldFont); DeleteObject(font);
    SelectObject(sheet.dc,oldPen); SelectObject(sheet.dc,oldBrush);
    for (int y=0; y<side; ++y) for (int x=0; x<side; ++x) {
        const uint32_t rgb=sheet.pixels[y*side+x]&0xffffff;
        pixels[y*side+x]=(x<cell && y<cell) ? retail_stick_pixel(stick,palette,x,y,cell,cell) :
                         rgb ? 0xff000000u|rgb : 0u;
    }
    return true;
}

static FrontendArt &frontendArt() {
    static FrontendArt frontend;
    return frontend;
}

static int draw_caption(HDC dc,const uint8_t *font,const char *text,int x,int baseline,float scale,float aspect,uint32_t tint=0xffffff) {
    // The frontend stores its glyph rectangles, baseline offsets and character map together.
    struct Glyph { uint32_t atlas; int16_t page,left,top,right,bottom,ascent; };
    static_assert(sizeof(Glyph)==16);
    const auto &atlas=frontendArt().get(DebugArt::typeface,recomp_enhanced_art()!=0);
    if (!atlas.bitmap) return 0;
    HDC glyphDC=atlas.dc;
    if (dc && tint!=0xffffff) {
        // Reuse the font coverage for printed text on light paper. Never
        // recolor the shared atlas used by menus and the Arcade results.
        static Image ink;
        static const Image *source=nullptr;
        static uint32_t color=0;
        if (!ink.dc && !ink.allocate(1024,1024)) return 0;
        if (!ink.bitmap || atlas.width>ink.width || atlas.height>ink.height) return 0;
        if (source!=&atlas || color!=tint) {
            GdiFlush();
            for (int y=0;y<atlas.height;++y) for (int x=0;x<atlas.width;++x) {
                unsigned a=atlas.pixels[y*atlas.width+x]>>24;
                ink.pixels[y*ink.width+x]=(a<<24) | ((((tint&0xff00ff)*a)>>8)&0xff00ff)
                    | ((((tint&0xff00)*a)>>8)&0xff00);
            }
            source=&atlas; color=tint;
        }
        glyphDC=ink.dc;
    }
    const auto &tracking=*reinterpret_cast<const int16_t*>(font+0x1104);
    const auto &space=*reinterpret_cast<const uint16_t*>(font+0x1102);
    const int density=atlas.width/256;
    const float horizontal=aspect*scale;
    int pen=0;
    for (const unsigned char *ch=reinterpret_cast<const unsigned char*>(text);*ch;++ch) {
        if (*ch==' ') { pen+=space; continue; }
        Glyph glyph;
        memcpy(&glyph,font+16*font[0x1000+*ch],sizeof glyph);
        if (glyph.left<0 || glyph.top<0 || glyph.right>256 || glyph.bottom>256 ||
            glyph.left>=glyph.right || glyph.top>=glyph.bottom) continue;
        const int width=glyph.right-glyph.left,height=glyph.bottom-glyph.top;
        const int start=std::lround(pen*horizontal);
        if (dc) GdiAlphaBlend(dc,x+start,baseline-int(std::lround(glyph.ascent*scale)),
            int(std::lround((pen+width)*horizontal))-start,int(std::lround(height*scale)),glyphDC,
            glyph.left*density,glyph.top*density,width*density,height*density,{AC_SRC_OVER,0,255,AC_SRC_ALPHA});
        pen+=width+tracking;
    }
    return int(std::lround(std::max(0,pen-tracking)*horizontal));
}

int draw_frontend_caption(HDC dc,const uint8_t *font,const char *text,int x,int baseline,float scale,uint32_t tint) {
    return draw_caption(dc,font,text,x,baseline,scale,.90f,tint);
}

// Cache only coverage. The movie thread can composite the original glyphs
// over the moving smoke without touching the game's font or a device context.
std::vector<uint8_t> frontend_result_row(const uint8_t *font, const char *label, const char *value,
                                         int width, int height) {
    Image row;
    if (!row.allocate(width,height)) return {};
    std::fill_n(row.pixels, width*height, 0u);
    // The arcade results stretch the original 4:3 interface to fit 16:9.
    float scale = height / 49.f;
    auto draw = [&](HDC dc, const char *text, int x = 0) {
        return draw_caption(dc,font,text,x,height*3/4,scale,1.20f);
    };
    const int occupied = draw(nullptr,label) + draw(nullptr,value);
    if (!occupied) return {};
    if (occupied > width*.91f) scale *= width*.91f/occupied;
    draw(row.dc,label);
    draw(row.dc,value,width-draw(nullptr,value));
    GdiFlush();
    std::vector<uint8_t> mask(width*height);
    for (int i=0; i<width*height; ++i) mask[i] = uint8_t(row.pixels[i] >> 24);
    return mask;
}

// Only load the magazine when it is first opened. Its coordinates are
// independent of the original texture enhancement preference.
bool draw_magazine_piece(HDC dc,int x,int y,int w,int h,int u,int v,int sw,int sh) {
    struct Magazine : Image { Magazine() { loadPng(*this,L"media/s-mart.png"); } };
    static Magazine art;
    if (!art.bitmap || art.width!=3600 || art.height!=900) return false;
    return GdiAlphaBlend(dc,x,y,w,h,art.dc,u,v,sw,sh,BLENDFUNCTION{AC_SRC_OVER,0,255,AC_SRC_ALPHA})!=0;
}

bool draw_debug_art(DebugArt art, HDC dc, int x, int y, int width, int height, BYTE opacity) {
    const Image &im = frontendArt().get(art,recomp_enhanced_art() != 0);
    if (!im.bitmap) return false;
    if (art == DebugArt::wordmark) {
        int fittedWidth = std::min(width,MulDiv(height,im.width,im.height));
        int fittedHeight = MulDiv(fittedWidth,im.height,im.width);
        x += (width-fittedWidth)/2;
        y += (height-fittedHeight)/2;
        width = fittedWidth; height = fittedHeight;
    }
    return GdiAlphaBlend(dc,x,y,width,height,im.dc,0,0,im.width,im.height,
                                       BLENDFUNCTION{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA});
}

#pragma once
#include <windows.h>
#include <algorithm>

// The same brass rim, dark face and lettering for both the native font
// atlas and the window's panels. Coordinates here are physical pixels.
inline void draw_keycap(HDC dc,const wchar_t *name,int l,int top,int r,int bottom) {
    const int saved=SaveDC(dc);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    const int h=bottom-top, bevel=std::max(1,h/16), cut=std::max(2,h/6);
    auto plate=[&](int a,int b,int c,int d,int k,COLORREF tint) {
        POINT corners[]={{a+k,b},{c-k,b},{c,b+k},{c,d-k},
                         {c-k,d},{a+k,d},{a,d-k},{a,b+k}};
        SetDCBrushColor(dc,tint);
        Polygon(dc,corners,8);
    };
    plate(l,top+bevel,r,bottom+bevel,cut,RGB(10,8,4));
    plate(l,top,r,bottom,cut,RGB(104,72,34));
    plate(l,top,r,bottom-2*bevel,cut,RGB(213,176,100));
    plate(l+bevel,top+bevel,r-bevel,bottom-2*bevel,cut-bevel,RGB(36,33,19));
    plate(l+2*bevel,top+2*bevel,r-2*bevel,bottom-3*bevel,
          std::max(1,cut-2*bevel),RGB(14,21,13));
    RECT glint{l+cut,top,r-cut,top+1};
    SetDCBrushColor(dc,RGB(255,229,153));
    FillRect(dc,&glint,(HBRUSH)GetStockObject(DC_BRUSH));
    const int cx=(l+r)/2,cy=(top+bottom)/2-bevel;
    constexpr COLORREF parchment=RGB(255,237,183);
    if (name[0]>=0x2190 && name[0]<=0x2193 && !name[1]) {
        const int len=std::min(r-l,h)*27/100;
        const int wing=std::max(2,len*2/3), stem=std::max(1,len/4);
        const int dx=*name==0x2190?-1:*name==0x2192?1:0;
        const int dy=*name==0x2191?-1:*name==0x2193?1:0;
        auto at=[&](int u,int v)->POINT {return {cx+dx*u-dy*v,cy+dy*u+dx*v};};
        POINT arrow[]={at(len,0),at(0,-wing),at(0,-stem),at(-len,-stem),
                       at(-len,stem),at(0,stem),at(0,wing)};
        SetDCBrushColor(dc,parchment);
        Polygon(dc,arrow,7);
    } else {
        int size=std::max(8,h*59/100);
        const int room=std::max(1,r-l-6*bevel);
        auto face=[&]() {
            return CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Book Antiqua");
        };
        HFONT f=face();
        const auto old=SelectObject(dc,f);
        SIZE ext{};
        GetTextExtentPoint32W(dc,name,int(wcslen(name)),&ext);
        if (ext.cx>room) {
            SelectObject(dc,old); DeleteObject(f);
            size=std::max(7,size*room/int(ext.cx));
            f=face(); SelectObject(dc,f);
        }
        RECT box{l+bevel,top-bevel,r-bevel,bottom-bevel};
        SetTextColor(dc,parchment);
        DrawTextW(dc,name,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,old); DeleteObject(f);
    }
    RestoreDC(dc,saved);
}

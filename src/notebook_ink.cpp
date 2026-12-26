#include "notebook_ink.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <utility>
#include <vector>

namespace notebook {
namespace {
struct Dot {
    uint16_t order{};
    uint8_t density{};
};
struct Glyph {
    int width{}, height{}, ascent{}, count{};
    std::vector<uint8_t> left, right;
    std::vector<Dot> dots;
};

struct Archive {
    std::array<uint8_t,256> index{};
    std::vector<Glyph> glyphs;

    explicit Archive(const char *file) {
        index.fill(255);
        std::ifstream stream(file,std::ios::binary);
        const std::vector<uint8_t> data{std::istreambuf_iterator<char>(stream),{}};
        constexpr size_t table=4+256*4, record=20;
        if (data.size()<table) return;
        auto word=[&](size_t at) {return unsigned(data[at]) | (unsigned(data[at+1])<<8);};
        const unsigned count=word(0);
        size_t offset=table+record*count;
        if (count>255 || offset>data.size()) return;
        std::vector<Glyph> decoded;
        for (unsigned i=0;i<count;++i) {
            const size_t entry=table+i*record;
            Glyph g;
            g.count=word(entry); g.ascent=word(entry+2);
            g.width=data[entry+4]; g.height=data[entry+5];
            // The two row contours are followed by ink deposits in nib order.
            if (!g.width || !g.height || offset+2*g.height+3*g.count>data.size()) return;
            g.left.assign(data.begin()+offset,data.begin()+offset+g.height);
            offset+=g.height;
            g.right.assign(data.begin()+offset,data.begin()+offset+g.height);
            offset+=g.height;
            g.dots.resize(g.width*g.height);
            for (int j=1;j<=g.count;++j,offset+=3) {
                int x=data[offset], y=data[offset+1];
                if (x>=g.width || y>=g.height) return;
                g.dots[y*g.width+x]={uint16_t(j),uint8_t(255-data[offset+2])};
            }
            decoded.push_back(std::move(g));
        }
        glyphs.swap(decoded);
        for (size_t c=0;c<index.size();++c) index[c]=data[4+c*4];
    }
    const Glyph *find(wchar_t c) const {
        const unsigned n=unsigned(c);
        if (n>=index.size() || index[n]>=glyphs.size()) return nullptr;
        return &glyphs[index[n]];
    }
};
const Archive &letters() {
    static const Archive font("game/GFX/StdFont.fnt");
    return font;
}
const Archive &marks() {
    static const Archive pics("game/GFX/StdPics.fnt");
    return pics;
}
int pairSpacing(const Glyph &a,const Glyph &b) {
    int distance=a.width/2;
    for (int y=std::max(-a.ascent,-b.ascent);y<std::min(a.height-a.ascent,b.height-b.ascent);++y) {
        int previous=a.right[y+a.ascent], next=b.left[y+b.ascent];
        if (previous!=255 && next!=255) distance=std::max(distance,previous-next+2);
    }
    return distance;
}

constexpr int spaceWidth=9, exclamationWidth=8;
// Spaces and the exclamation mark end a joined run. The disc font supplies
// the apostrophe flick and full stop used to write the missing exclamation.
template <class Draw>
float layout(const wchar_t *text,size_t length,Draw draw) {
    float x=0;
    const Glyph *last=nullptr;
    for (size_t i=0;i<length;++i) {
        const auto c=text[i];
        const Glyph *g=letters().find(c);
        if (last) x+=g ? pairSpacing(*last,*g) : last->width;
        draw(c,g,x);
        if (!g) x+=c==L'!' ? exclamationWidth : spaceWidth;
        last=g;
    }
    return x+(last ? last->width : 0);
}
float coverage(const Glyph &g,int x,int y,int written) {
    if (x<0 || x>=g.width || y<0 || y>=g.height) return 0.f;
    const Dot pixel=g.dots[y*g.width+x];
    return pixel.order<=written ? float(pixel.density) : 0.f;
}
float sample(const Glyph &g,float x,float y,int written) {
    const int ix=int(std::floor(x)), iy=int(std::floor(y));
    const float dx=x-ix,dy=y-iy;
    return (1-dy)*((1-dx)*coverage(g,ix,iy,written)+dx*coverage(g,ix+1,iy,written))+
               dy*((1-dx)*coverage(g,ix,iy+1,written)+dx*coverage(g,ix+1,iy+1,written));
}
void stamp(Paper paper,const Glyph &g,float x,float y,float sx,float sy,
           float from,float to,uint32_t ink,float progress) {
    if (progress<=0 || sx<=0 || sy<=0 || to<=from) return;
    const int written=int(std::ceil(std::min(1.f,progress)*g.count));
    const int x0=std::max(0,int(std::floor(x))), y0=std::max(0,int(std::floor(y)));
    const int x1=std::min(paper.width,int(std::ceil(x+(to-from)*sx)));
    const int y1=std::min(paper.height,int(std::ceil(y+g.height*sy)));
    const float stepX=1.f/sx, stepY=1.f/sy;
    for (int py=y0;py<y1;++py) {
        auto *row=paper.pixels+size_t(py)*paper.width;
        const float v=(py+.5f-y)*stepY-.5f;
        for (int px=x0;px<x1;++px) {
            const float u=from+(px+.5f-x)*stepX-.5f;
            float a;
            if (sx<.8f || sy<.8f) {
                // Area-sample fine nib strokes when the sheet is displayed small.
                const float dx=.25f*stepX, dy=.25f*stepY;
                a=.25f*(sample(g,u-dx,v-dy,written)+sample(g,u+dx,v-dy,written)+
                        sample(g,u-dx,v+dy,written)+sample(g,u+dx,v+dy,written));
            } else a=sample(g,u,v,written);
            const unsigned amount=unsigned(a+.5f);
            if (!amount) continue;
            const unsigned paperColor=row[px], dry=256-amount;
            const unsigned rb=(((paperColor&0xff00ff)*dry+(ink&0xff00ff)*amount)>>8)&0xff00ff;
            const unsigned green=(((paperColor&0xff00)*dry+(ink&0xff00)*amount)>>8)&0xff00;
            row[px]=0xff000000u|rb|green;
        }
    }
}
// Draw the little margin cartoon at twice its design resolution, then sample
// it through the same nib mask as the notebook writing at each display size.
struct SketchPoint { float x,y; };
Glyph makeBoomstickDoodle() {
    Glyph art;
    art.width=224; art.height=112; art.count=1;
    art.dots.resize(art.width*art.height);
    auto stroke=[&](std::initializer_list<SketchPoint> path,float weight=1.35f,int density=244) {
        if (path.size()<2) return;
        auto a=path.begin();
        for (auto b=a+1;b!=path.end();a=b++) {
            const float ax=a->x*2, ay=a->y*2, dx=(b->x-a->x)*2, dy=(b->y-a->y)*2;
            const float length2=dx*dx+dy*dy;
            const int top=std::max(0,int(std::floor(std::min(ay,ay+dy)-weight-1)));
            const int bottom=std::min(art.height,int(std::ceil(std::max(ay,ay+dy)+weight+1)));
            const int left=std::max(0,int(std::floor(std::min(ax,ax+dx)-weight-1)));
            const int right=std::min(art.width,int(std::ceil(std::max(ax,ax+dx)+weight+1)));
            for (int y=top;y<bottom;++y) for (int x=left;x<right;++x) {
                float vx=x+.5f-ax, vy=y+.5f-ay;
                const float t=length2 ? std::max(0.f,std::min(1.f,(vx*dx+vy*dy)/length2)) : 0.f;
                const float edge=weight+.5f-std::hypot(vx-t*dx,vy-t*dy);
                if (edge<=0) continue;
                auto &dot=art.dots[y*art.width+x];
                dot.order=1;
                dot.density=std::max(dot.density,uint8_t(density*std::min(1.f,edge)));
            }
        }
    };

    // Cut-down double barrels, break-action hinge, wooden grip and trigger guard.
    stroke({{2,39},{6,34},{10,29},{13,28},{35,22},{36,23},{37,27},{15,33},{12,33},
            {9,36},{5,43},{2,42},{2,39}},1.7f);
    stroke({{13,30.5f},{24,27.7f},{35.6f,24.5f}});
    stroke({{33.7f,22.6f},{34.2f,25},{35.4f,27.4f}},1.f);
    stroke({{8,33},{11,32},{14,33.5f},{16,34},{15,36.7f},{12,38},{9,37}});
    stroke({{12,33.4f},{12.8f,35.7f}},1.f);
    stroke({{4,39},{6.5f,36.8f}},.85f,201);

    // The open star and two short flying marks separate the muzzle from the hit.
    stroke({{39,25},{44,22},{42,16},{48,21},{52,14},{51,22},{59,20},
            {53,25},{58,30},{50,28},{47,34},{46,28},{40,30},{43,26}},1.35f);
    stroke({{56,17},{61,14.5f}},1.05f);
    stroke({{59,25},{64,23.9f}},1.1f);
    stroke({{63,28},{66,29}},.9f);

    // Tilted head, hollow eyes, crooked teeth and a torn shirt. Each limb
    // has its own silhouette so the recoil still reads on the original display.
    stroke({{77,18},{73.8f,16},{72,13},{70.6f,12},{73.2f,10},{72.5f,7.5f},{75,6},
            {75,4},{78,4},{80,2.2f},{82.5f,3.3f},{85,1.8f},{86.5f,4},{89.2f,4.5f},
            {88,7.4f},{89.5f,9.5f},{87.4f,13.3f},{85,15},{84,19}},1.65f);
    stroke({{73.8f,8.8f},{76.4f,7.8f},{77.4f,9.2f},{75.1f,10.1f},{73.8f,8.8f}},1.15f);
    stroke({{79.4f,8},{82.2f,6},{84,6.6f},{82.1f,8.5f},{79.4f,8}},1.2f);
    stroke({{77.6f,9.7f},{76.2f,12},{78.3f,11.6f}},.85f);
    stroke({{74.5f,13.5f},{77.8f,13},{82.6f,11},{81.2f,14.5f},{78.4f,15.9f},{75.7f,15}},1.15f);
    stroke({{78.5f,13.3f},{79.4f,14.4f},{80.1f,12.7f}},.7f,210);
    stroke({{84.6f,10.1f},{86.4f,8.7f}},.8f);
    stroke({{77,17.8f},{75,19.3f},{71.5f,23},{70.4f,27.8f},{65,33.9f},{68.4f,32.9f},
            {68,35.1f},{71.6f,33.9f},{73.5f,35.4f},{76.2f,33.9f},{78,30.4f},{82.2f,28},{84.5f,23.5f}},1.65f);
    stroke({{76.8f,18.2f},{78.1f,22.8f},{82.6f,19},{84,18.7f}},1.25f);
    stroke({{72.4f,28.2f},{76.6f,26.2f},{74.9f,29.8f}},1.f);
    stroke({{69.6f,31.4f},{72,30.4f}},.85f);
    // One hand flies back over the shoulder, the other splays toward the muzzle.
    stroke({{83.9f,19.2f},{90.1f,20},{95.4f,12},{97.1f,10.8f},{98.2f,6.9f},
            {99.7f,7.2f},{99.6f,10.3f},{103,7.2f},{104,8.4f},{101.7f,12.3f},{105,10.8f},
            {103.8f,13.8f},{99,15.7f},{94.2f,23},{91.2f,25.1f},{85.1f,24.2f}},1.45f);
    stroke({{86.5f,20},{85.2f,22},{87,21.6f},{86.2f,24.2f}},1.f);
    stroke({{75,19.7f},{70.6f,18.5f},{66,13.5f},{62,11.8f},{64,15},
            {60.5f,14.8f},{61,16.8f},{65.2f,17.5f},{68.7f,22.5f},{72.3f,24}},1.35f);
    // Buckled knees and two scuffed boots beneath the backward lean.
    stroke({{66,33.6f},{61.7f,35.2f},{57.6f,38.3f},{56.5f,41},{60,46.8f},
            {57,48.8f},{53,49.7f},{51.4f,51.1f},{51.3f,53},{59,52.9f},{64.2f,49.3f},
            {65,46.5f},{61.8f,40.9f},{69.8f,37.4f}},1.65f);
    stroke({{69.3f,36.6f},{73,41.5f},{79.5f,45.4f},{80.4f,49.7f},{84,51.5f},
            {91.7f,51.3f},{92.7f,50.1f},{90.7f,48.6f},{86.1f,47.4f},{84.1f,42.2f},
            {78.8f,38.9f},{76.5f,34.1f}},1.65f);
    stroke({{59.1f,46.2f},{62,46.1f},{64.8f,45.2f}},1.f);
    stroke({{79.6f,45.5f},{84.4f,43.8f}},1.f);
    stroke({{92.4f,2.9f},{94.7f,5},{95.4f,7.1f}},.95f,213);
    stroke({{100.7f,20.2f},{104.8f,18.1f},{107.4f,14.7f}},1.05f,223);
    stroke({{103.8f,22.2f},{107.5f,20.3f},{110,17.7f}},.8f,199);
    return art;
}

}

bool incantation(Paper paper,const wchar_t *text,float centerX,float baseline,float width,float scale,uint32_t ink) {
    static const Archive script("game/GFX/Spells.fnt");
    if (script.glyphs.empty()) return false;
    auto line=[&](float start,bool draw) {
        float advance=0;
        for (auto s=text;*s;++s) {
            // The spell font has a comma but no apostrophe.
            bool flick=*s==L'\'';
            auto *g=script.find(flick ? L',' : *s);
            if (!g) { advance+=11; continue; }
            if (draw) stamp(paper,*g,start+advance*scale,baseline-(flick?30:g->ascent)*scale,
                            scale,scale,0,float(g->width),ink,1);
            advance+=g->width+1;
        }
        return advance;
    };
    const float length=line(0,false);
    if (length<=0) return false;
    scale=std::min(scale,width/length);
    line(centerX-length*scale*.5f,true);
    return true;
}
static const Archive &spellPictures() {
    static const Archive symbols("game/GFX/Spellpic.fnt");
    return symbols;
}

bool spellDiagram(Paper paper,const DiagramPart *parts,size_t count,unsigned spell,
                  float centerX,float centerY,float width,float height,uint32_t ink,uint32_t red) {
    // Match the notebook renderer (0x3B070). The glyphs in Spellpic.fnt
    // share a baseline, including negative ascents on the circular runes.
    const auto &art=spellPictures();
    auto visit=[&](auto draw) {
        for (size_t i=0;i<count;++i) {
            const auto &part=parts[i];
            if (part.spell!=spell || !part.picture) continue;
            if (const auto *g=art.find(part.picture))
                draw(*g,int(part.x),part.baseline-int16_t(g->ascent),part.red ? red : ink);
        }
    };
    int l=32767,t=32767,r=-32768,b=-32768;
    visit([&](const Glyph &g,int x,int y,uint32_t) {
        l=std::min(l,x); t=std::min(t,y);
        r=std::max(r,x+g.width); b=std::max(b,y+g.height);
    });
    if (r<=l || b<=t) return false;
    const float scale=std::min(width/(r-l),height/(b-t));
    visit([&](const Glyph &g,int x,int y,uint32_t pigment) {
        stamp(paper,g,centerX+(x-(l+r)*.5f)*scale,centerY+(y-(t+b)*.5f)*scale,
              scale,scale,0,float(g.width),pigment,1);
    });
    return true;
}

void spellFrame(Paper paper,float left,float top,float right,float bottom,uint32_t ink) {
    // The diagonal pairs have very different widths. Anchor the outside
    // edges to one rectangle and give all four inscriptions the same scale.
    const float scale=std::min((right-left)/500.f,(bottom-top)/400.f);
    auto corner=[&](wchar_t id,bool east,bool south) {
        if (const auto *g=spellPictures().find(id))
            stamp(paper,*g,east ? right-scale*g->width : left,south ? bottom-scale*g->height : top,
                  scale,scale,0,float(g->width),ink,1);
    };
    corner(L'1',false,false); corner(L'4',true,false);
    corner(L'3',false,true);  corner(L'Z',true,true);
}

bool sigil(Paper paper,wchar_t id,float centerX,float centerY,float width,float height,uint32_t ink) {
    const Glyph *g=spellPictures().find(id);
    if (!g) return false;
    const float scale=std::min(width/g->width,height/g->height);
    stamp(paper,*g,centerX-g->width*.5f*scale,centerY-g->height*.5f*scale,
          scale,scale,0,float(g->width),ink,1);
    return true;
}

bool hasLetter(wchar_t c) {
    return letters().find(c) || (c==L' ' && !letters().glyphs.empty()) ||
           (c==L'!' && letters().find(L'\'') && letters().find(L'.'));
}
float measure(const wchar_t *text,size_t length) {
    return layout(text,length,[](wchar_t,const Glyph *,float){});
}
void write(Paper paper,const wchar_t *text,size_t length,float x,float baseline,float scale,uint32_t ink,float progress) {
    if (progress<=0) return;
    size_t lettersDone=0;
    const float drawThrough=progress<1 ? float(length)*progress : float(length);
    layout(text,length,[&](wchar_t c,const Glyph *g,float offset) {
        const float fraction=std::min(1.f,std::max(0.f,drawThrough-float(lettersDone++)));
        const float left=x+offset*scale;
        if (g) stamp(paper,*g,left,baseline-g->ascent*scale,scale,scale,0,float(g->width),ink,fraction);
        else if (c==L'!') {
            const auto *flick=letters().find(L'\'');
            const auto *dot=letters().find(L'.');
            if (flick && dot) {
                stamp(paper,*flick,left+2*scale,baseline-25*scale,scale,2.15f*scale,0,float(flick->width),ink,fraction*1.35f);
                stamp(paper,*dot,left,baseline-dot->ascent*scale,scale,scale,0,float(dot->width),ink,(fraction-.74f)/.26f);
            }
        }
    });
}
void boomstickDoodle(Paper paper,float x,float centerY,float width,uint32_t ink) {
    static const Glyph sketch=makeBoomstickDoodle();
    const float scale=width/sketch.width;
    stamp(paper,sketch,x,centerY-sketch.height*scale*.5f,scale,scale,0,float(sketch.width),ink,1);
}
bool mark(Paper paper,unsigned variant,float left,float right,float middle,float scale,uint32_t ink,float progress) {
    const Glyph *g=marks().find(wchar_t(L'1'+variant%8));
    if (!g || scale<=0 || right<=left) return false;
    if (progress<=0) return true;
    // Short words take a piece of a stroke at its original pen weight. Long
    // rules stretch the gesture horizontally without widening the nib vertically.
    const float span=std::min(float(g->width),(right-left)/scale);
    const float from=(g->width-span)*.5f;
    const float sx=(right-left)/span;
    // Center on the actual ink in this region, so the strike passes through
    // the x-height even for a cropped part of an angled stroke.
    float mass=0, moment=0;
    for (int y=0;y<g->height;++y) {
        for (int i=int(from);i<std::min(g->width,int(std::ceil(from+span)));++i) {
            const int density=g->dots[y*g->width+i].density;
            mass+=density; moment+=(y+.5f)*density;
        }
    }
    const float center=mass>0 ? moment/mass : g->height*.5f;
    const float visible=span*std::min(1.f,std::max(0.f,progress));
    stamp(paper,*g,left,middle-center*scale,sx,scale,from,from+visible,ink,1);
    return true;
}
}

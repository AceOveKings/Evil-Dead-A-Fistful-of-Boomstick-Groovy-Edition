// Render with the same paper, ink, diagrams and controller glyphs as the
// spell menu. All assets come from the player's installation.
namespace leaves {
using namespace survival;
constexpr int width=688,leaf=390,height=428;
constexpr uint32_t red=0x701310, brown=0x251712;
struct Volume : Panel {
    std::vector<uint32_t> blank,previousLeaf;
    uint64_t lastDeal=0,opened=0;
    unsigned cursor=3,wave=0;
    bool pad=false,backward=false,waiting=false;
    notebook::Paper sheet() const { return {bits,w,h}; }
    float unit() const { return scaleWidth/432.f; }
    void glyph(wchar_t id,int x,int y,int wide,int high,uint32_t pigment=brown) {
        GdiFlush();
        notebook::sigil(sheet(),id,float(px(x)),float(px(y)),float(px(wide)),float(px(high)),pigment);
    }
    void diagram(unsigned spell,int x,int y,int wide,int high) {
        GdiFlush();
        const auto *parts=guest<notebook::DiagramPart>(0x15ff98);
        notebook::spellDiagram(sheet(),parts,40,spell,float(px(x)),float(px(y)),
                               float(px(wide)),float(px(high)),brown,red);
    }
    void heading(const wchar_t *name,int x,int baseline,int wide,float scale,uint32_t pigment) {
        GdiFlush();
        if (!notebook::incantation(sheet(),name,float(px(x)),float(px(baseline)),float(px(wide)),scale*unit(),pigment))
            ink(name,x-wide/2,baseline-22,x+wide/2,baseline+6,normal,RGB(57,18,13),DT_CENTER);
    }
    int caption(const std::string &text,int x,int baseline,int wide,float size,bool bright=false,bool measure=false) {
        const auto *font=guest<uint8_t>(0x162952c);
        float scale=size*unit();
        int extent=draw_frontend_caption(nullptr,font,text.c_str(),0,0,scale);
        if (measure) return extent;
        if (!extent) {
            std::wstring fallback(text.begin(),text.end());
            ink(fallback.c_str(),x-wide/2,baseline-16,x+wide/2,baseline+5,small,bright ? RGB(245,237,196):RGB(40,16,10),DT_CENTER);
            return 0;
        }
        if (extent>px(wide)) {
            scale*=float(px(wide))/extent;
            extent=draw_frontend_caption(nullptr,font,text.c_str(),0,0,scale);
        }
        draw_frontend_caption(dc,font,text.c_str(),px(x)-extent/2,px(baseline),scale,bright ? 0xffffff:brown);
        return extent;
    }
    void effect(const std::string &words) {
        std::vector<std::string> lines;
        float size=.71f;
        for (;;) {
            lines.clear();
            std::string line;
            for (size_t start=0;start<words.size();) {
                auto end=words.find(' ',start);
                auto word=words.substr(start,end-start);
                auto trial=line.empty() ? word : line+" "+word;
                if (!line.empty() && caption(trial,0,0,0,size,false,true)>px(252)) {
                    lines.push_back(line);
                    line=word;
                } else line=trial;
                if (end==std::string::npos) break;
                start=end+1;
            }
            lines.push_back(line);
            if (lines.size()<=4 || size<=.60f) break;
            size-=.05f;
        }
        const int step=std::min(21,83/int(lines.size()));
        int y=299-step*(int(lines.size())-1)/2;
        for(auto &line:lines) { caption(line,495,y,253,size); y+=step; }
    }
    // Keep the stock spell parchment, cropping out the sprite's printed side
    // strip. Only the outer few pixels expose the pages under the open spread.
    void paper(bool upgrades=true) {
        rect(0,0,width,height,RGB(3,5,2));
        const int mid=w/2,bottom=px(leaf),trim=px(68);
        if (!draw_debug_art(DebugArt::spellPaper,dc,-trim,0,mid+trim,bottom))
            rect(0,0,width/2,leaf,RGB(190,178,152));
        GdiFlush();
        for (int y=0;y<bottom;++y)
            std::reverse_copy(bits+size_t(bottom-1-y)*w,bits+size_t(bottom-1-y)*w+mid,bits+size_t(y)*w+(w-mid));

        // Fixed, slightly uneven cut edges. Measure the wear in book units so
        // it doesn't crawl on resize or change when the selection moves.
        auto fray=[](float p) {
            return .86f*std::sin(p*.117f)+.56f*std::sin(p*.49f)+.32f*std::sin(p*1.91f);
        };
        const float scale=unit();
        std::vector<float> top(w),base(w);
        for (int x=0;x<w;++x) {
            const float t=std::abs(mid-x)/float(mid), bow=4*t*(1-t);
            top[x]=8-4*bow+fray(x/scale);
            base[x]=8-4*bow+fray(151+x/scale);
        }
        for (int y=0;y<bottom;++y) {
            auto *line=bits+size_t(y)*w;
            const float left=8+fray(y/scale),right=8+fray(78+y/scale);
            for (int x=0;x<w;++x) {
                const float dx=std::min(x/scale-left,(w-1-x)/scale-right);
                const float dy=std::min(y/scale-top[x],(bottom-1-y)/scale-base[x]);
                const float d=std::min({dx,dy,(dx+dy-4)*.71f});
                if (d < -5) { line[x]=d < -7 ? 0x030502 : 0x362117; continue; }
                const float gutter=std::max(0.f,1.f-std::abs(mid-x)/(.14f*mid));
                const float border=std::max(0.f,1.f-std::max(d,0.f)/23);
                float light=1.06f-.55f*gutter*gutter-.26f*border*border;
                if (d<0) light=d < -4 ? .35f : d < -3 ? .65f : d < -2 ? .46f : d < -.8f ? .86f : .43f;
                if (x==mid) light=.22f;
                const unsigned col=line[x];
                auto dye=[&](unsigned c,float ratio){return unsigned(std::min(255.f,(c&255)*ratio*light));};
                line[x]=(dye(col>>16,1.06f)<<16)|(dye(col>>8,1.f-.09f*border)<<8)|dye(col,.92f-.20f*border);
            }
        }
        draw_debug_art(DebugArt::spatter,dc,px(257),px(10),px(75),px(80),105);
        draw_debug_art(DebugArt::spatter,dc,px(357),px(295),px(73),px(84),86);
        if (!upgrades) return;
        heading(L"Pages of the",196,40,219,.49f,brown);
        heading(L"Necronomicon",196,78,238,.94f,red);
        GdiFlush();
        notebook::mark(sheet(),2,float(px(93)),float(px(298)),float(px(90)),.52f*unit(),red);
        GdiFlush();
        blank.assign(bits,bits+size_t(w)*h);
    }
    void illustration(const Choice &c) {
        if (c.power==Power::apprentice) {
            diagram(c.item,495,143,186,149);
            return;
        }
        GdiFlush();
        notebook::spellFrame(sheet(),float(px(398)),float(px(66)),float(px(592)),float(px(222)),red);
        wchar_t mark=0;
        switch (survival::page(c.power).sign) {
            case Sign::gun: case Sign::shells: case Sign::drum:
                notebook::boomstickDoodle(sheet(),float(px(416)),float(px(144)),float(px(159)),brown);
                break;
            case Sign::saw: mark=c.power==Power::bloodbath ? L'2' : L'V'; break;
            case Sign::health: mark=c.power==Power::bloodMoney ? L'G' : L'5'; break;
            case Sign::mana: mark=L'S'; break;
            case Sign::spell: mark=L'7'; break;
            case Sign::crown: mark=L'G'; break;
            case Sign::sword: mark=L'2'; break;
            case Sign::fire: mark=L'P'; break;
            case Sign::shot: mark=L'8'; break;
        }
        if (mark) glyph(mark,495,143,136,129);
    }
    void controls(bool canReroll) {
        if (waiting) {
            caption("Release attack buttons to choose",width/2,414,width-30,.69f,true);
            return;
        }
        static constexpr const char *labels[]={"Browse","Take page","Reroll"};
        const int left=canReroll ? 158 : 230;
        for (int i=0;i<(canReroll ? 3 : 2);++i) {
            const int x=left+i*145;
            if (pad) art(i==0 ? DebugArt::stick : i==1 ? DebugArt::accept:DebugArt::faceX,x-24,398,23,22);
            else if (!i) {
                keycap(L"\u2190",x-38,409,17);
                keycap(L"\u2192",x-19,409,17);
            } else if (i==1) keycap(L"Enter",x-39,409,39);
            else keycap(L"R",x-18,409,18);
            int span=MulDiv(caption(labels[i],0,0,0,.69f,true,true),432,scaleWidth);
            caption(labels[i],x+6+span/2,414,105,.69f,true);
        }
    }
    void compose(const Spread &v,bool controller) {
        const bool first=!current;
        if (first) paper();
        if (first || wave!=v.wave) {
            previousLeaf.clear();
        } else if (lastDeal!=v.edition || cursor!=v.selected) {
            backward=lastDeal==v.edition && v.selected==(cursor+2)%3;
            previousLeaf.assign(bits,bits+size_t(w)*px(leaf));
            opened=xbox_HostNowNs();
        }
        current=true; lastDeal=v.edition; cursor=v.selected; wave=v.wave; pad=controller;
        std::copy(blank.begin(),blank.end(),bits);
        const auto &c=v.choices[cursor];
        const auto &p=survival::page(c.power);
        illustration(c);
        heading(p.title,495,46,248,.72f,red);
        if (v.milestone) {
            const auto bonus=std::to_string(v.milestone)+" kills    "+(v.twoLeft() ? "Pick two" : "Pick one more");
            caption(bonus,196,114,243,.68f);
        } else caption("Wave "+std::to_string(v.wave)+" cleared",196,114,242,.68f);
        constexpr const char *grade[]={"Common","Rare","Legendary","Cursed"};
        for (unsigned i=0;i<3;++i) {
            const bool active=i==cursor;
            const int y=147+i*57;
            const auto &choice=v.choices[i];
            const auto &entry=survival::page(choice.power);
            if (active) {
                glyph(L'>',77,y-5,26,15,red);
                glyph(L'<',314,y-5,26,15,red);
            }
            heading(choice.power==Power::shop ? itemName(choice) : entry.title,
                    196,y,active ? 196 : 216,active ? .65f:.56f,active ? red:brown);
            if (i==v.claimed) {
                heading(L"Taken",196,y+24,134,.50f,red);
                continue;
            }
            std::string sub=grade[unsigned(entry.grade)];
            if (entry.limit>1) sub+="   Rank "+std::to_string(choice.level)+" of "+std::to_string(entry.limit);
            caption(sub,196,y+24,218,.54f);
        }
        caption("Health "+std::to_string(v.health)+"/"+std::to_string(v.capacity)+
                "    Magic "+std::to_string(v.magic)+"/"+std::to_string(v.maxMagic),196,318,249,.61f);
        caption(v.rerolls ? "Rerolls left   "+std::to_string(v.rerolls)+" of "+std::to_string(Book::rerollsPerRun)
                          : "No rerolls left",196,343,253,.61f);
        auto *name=itemName(c);
        heading(*name ? name : p.grade==Grade::cursed ? L"Curse" : p.limit ? L"For this run" : L"Supplies",495,246,246,.56f,red);
        if (c.power==Power::shop && c.item==22) effect("Load flares, dynamite or Molotovs. Get six of each.");
        else if (c.power==Power::shop && c.item==19) effect("Get six Molotovs. Throw them or use the grenade launcher.");
        else if (c.power==Power::shop && c.item==26) effect("Get six sticks of dynamite. Throw them or use the grenade launcher.");
        else effect(p.text);
        glyph(L'*',495,353,37,29,red);
        controls(v.rerolls!=0);
        GdiFlush();
    }
};
// A bound sheet bends as it turns. Integrate equal lengths along each row,
// starting at the spine. A little twist lets the bottom corner move first.
// Drawing from the binding outwards puts the curled tip in front of the
// printed face, even on frames where both sides of the sheet are visible.
uint32_t shade(uint32_t c,unsigned k) {
    return ((((c&0xff00ff)*k)>>8)&0xff00ff) | ((((c&0xff00)*k)>>8)&0xff00);
}
void turn(const Volume &book,uint32_t *pixels,int stride,int x,int y,float t) {
    constexpr int strips=40;
    constexpr float pi=3.14159265f;
    const int w=book.w,mid=w/2,H=book.px(leaf),dir=book.backward ? -1 : 1;
    const float phase=t*(.45f+1.65f*t-1.10f*t*t);
    const float swing=std::sin(pi*phase);
    const float step=float(mid)/strips;
    struct Bend { float c,s; };
    Bend curve[strips];
    for (int i=0;i<strips;++i) {
        const float u=(i+.5f)/strips;
        const float angle=swing*(1.28f*u*u-.43f);
        curve[i]={std::cos(angle),std::sin(angle)};
    }
    struct Point { int x; float sourceY; };
    Point edge[strips+1];
    for (int row=-std::min(y,book.px(28));row<H;++row) {
        const float v=row/float(H);
        const float angle=phase*pi+swing*(v-.48f)*.48f;
        const float c=std::cos(angle),s=std::sin(angle);
        float reach=0,lift=0;
        int low=mid,high=mid;
        edge[0]={mid,float(row)};
        for (int i=0;i<strips;++i) {
            reach+=step*(c*curve[i].c-s*curve[i].s);
            lift+=(s*curve[i].c+c*curve[i].s)/strips;
            const float zoom=1.f+.056f*lift;
            const int column=std::max(0,std::min(w,int(mid+dir*reach+.5f)));
            const float sy=(row-H*.5f+H*.039f*lift)/zoom+H*.5f;
            edge[i+1]={column,sy};
            low=std::min(low,column); high=std::max(high,column);
        }
        auto *line=pixels+size_t(y+row)*stride+x;
        // The shadow widens as the leaf lifts from the book.
        if (row>=0) {
            const int blur=2+int(mid*.15f*swing);
            const int shift=int(mid*.085f*swing);
            const int a=low+shift,b=high+shift;
            for (int j=std::max(0,a-blur);j<std::min(w,b+blur);++j) {
                const int falloff=blur-std::max({a-j,j-b,0});
                line[j]=shade(line[j],256-int(131*swing*falloff/blur));
            }
        }
        for (int i=0;i<strips;++i) {
            const auto a=edge[i],b=edge[i+1];
            if (a.x==b.x) continue;
            const int side=b.x>a.x ? 1 : -1;
            const bool face=side==dir;
            const auto *paper=face ? book.previousLeaf.data() : book.bits;
            const float tangent=c*curve[i].c-s*curve[i].s;
            const float light=.63f+.34f*std::abs(tangent)+(face ? .16f : -.14f)*tangent*swing;
            const auto tint=unsigned(256*std::min(1.f,light));
            const int n=std::abs(b.x-a.x);
            const float delta=(b.sourceY-a.sourceY)/n;
            const float dx=step/n;
            float sy=a.sourceY+.5f*(1+delta),u=step*i+.5f*dx;
            for (int k=0;k<n;++k,sy+=delta,u+=dx) {
                if (sy<0 || sy>=H) continue;
                const int sx=side>0 ? mid+int(u) : mid-1-int(u);
                const unsigned col=paper[size_t(int(sy))*w+std::max(0,std::min(w-1,sx))];
                if ((col&0xffffff)==0x030502) continue;
                const int j=side>0 ? a.x+k : a.x-k-1;
                line[j]=shade(col,tint);
            }
        }
        // Catch a thin glint on the leading crease while it is edge-on.
        if (row>book.px(7) && row<H-book.px(12) && swing>.65f) {
            const int tip=dir>0 ? high-1 : low;
            line[tip]=shade(line[tip],136)+0x675535;
        }
    }
}

float ease(float f) { return f*f*(3-2*f); }
void showBook(Volume &book,uint32_t *pixels,int w,int h,unsigned elapsed) {
    const int x=(w-book.w)/2,y=(h-book.h)/2;
    const float t=book.previousLeaf.empty() ? 1.f : std::min(1.f,float((xbox_HostNowNs()-book.opened)*1.e-9/.49));
    const int bottom=book.px(leaf),mid=book.w/2;
    auto dim=[](uint32_t *p,int n) {
        for (int i=0;i<n;++i) p[i]=((p[i]&0xf8f8f8)>>3)+0x010501;
    };
    if (elapsed<PageInput::leadMs+PageInput::fadeMs) {
        const unsigned alpha=unsigned(256*ease(float(elapsed-PageInput::leadMs)/PageInput::fadeMs));
        dim(pixels,w*h);
        for (int j=0;j<book.h;++j) {
            const auto *src=book.bits+size_t(j)*book.w;
            auto *dst=pixels+size_t(y+j)*w+x;
            for (int k=0;k<book.w;++k)
                if ((src[k]&0xffffff)!=0x030502)
                    dst[k]=shade(src[k],alpha)+shade(dst[k],256-alpha);
        }
        return;
    }
    for (int j=0;j<h;++j) {
        auto *line=pixels+size_t(w)*j;
        if (j<y || j>=y+book.h) { dim(line,w); continue; }
        dim(line,x); dim(line+x+book.w,w-x-book.w);
        const size_t offset=size_t(j-y)*book.w;
        auto *dst=line+x;
        const auto *src=book.bits+offset;
        // Until the moving sheet covers it, the facing page stays put.
        const bool moving=t<1 && j-y<bottom;
        const auto *left=moving && !book.backward ? book.previousLeaf.data()+offset : src;
        const auto *right=moving && book.backward ? book.previousLeaf.data()+offset : src;
        if (j-y<book.px(13) || j-y>=book.px(leaf-13)) {
            dim(dst,book.w);
            for(int k=0;k<book.w;++k) {
                const auto color=k<mid ? left[k] : right[k];
                if ((color&0xffffff)!=0x030502) dst[k]=color;
            }
        } else {
            std::copy_n(left,mid,dst);
            std::copy_n(right+mid,book.w-mid,dst+mid);
        }
    }
    if (t<1) turn(book,pixels,w,x,y,t);
}
void paint(uint32_t *pixels,int w,int h,const Spread &v,bool controller,unsigned elapsed,bool waiting) {
    static Volume book;
    if (elapsed<PageInput::leadMs) {
        // Let the final hit register before bringing up the book. The world
        // and survival clock are already paused, including during this fade.
        book.wave=0;
        const unsigned light=256-unsigned(224*ease(float(elapsed)/PageInput::leadMs));
        for (size_t n=0;n<size_t(w)*h;++n) pixels[n]=shade(pixels[n],light);
        return;
    }
    const int ref=std::min(MulDiv(w,408,width),MulDiv(h,380,height));
    if (ref<48 || !book.resize(MulDiv(ref,width,432),height,ref)) return;
    if (!book.current || book.lastDeal!=v.edition || book.cursor!=v.selected ||
        book.pad!=controller || book.waiting!=waiting || book.version!=revision) {
        book.version=revision;
        book.waiting=waiting;
        book.compose(v,controller);
    }
    showBook(book,pixels,w,h,elapsed);
}

// The casting interpreter uses a 13-word record per spell. Keep the
// sequences in the same order as the casting test, including repeat taps.
void spellButton(Volume &book,unsigned logical,int center,int y,bool controller,int side=22) {
    static constexpr DebugArt faces[]={DebugArt::accept,DebugArt::cancel,DebugArt::faceX,DebugArt::faceY};
    static constexpr const wchar_t *names[]={L"A",L"B",L"X",L"Y",L"LB",L"RB",L"LT",L"RT",
        L"\u2191",L"\u2193",L"\u2190",L"\u2192",L"Start",L"Back",L"LS",L"RS"};
    if (!controller) {
        using B=controls::Bind;
        static constexpr B keys[]={B::SpellA,B::SpellB,B::SpellX,B::SpellY,
                                   B::RightHand,B::LeftHand,B::Target,B::Cast};
        book.keycap(desktopKey(keys[logical]).c_str(),center-11,y,22);
        return;
    }
    unsigned button=sourceButton(logical);
    if (button<4 && book.art(faces[button],center-side/2,y-side/2,side,side)) return;
    if (button>=4 && button<8) book.shoulder(button,center-14,y);
    else book.keycap(button>=12 ? auxButton(button) : names[button],center-15,y,30);
}

void spellList(Volume &book,bool controller) {
    // English spell list order in the player's text bank.
    static constexpr const wchar_t *names[]={
        L"Stun",L"Extra Strength",L"Summon",L"Seismic Wave",L"Rain of Fire",L"Possess Deadite",
        L"Possess Guardian",L"Possess Dog",L"Possess Slavelord",L"Possess Warrior",L"Lightning",L"Dispel Runic Lock"
    };
    static constexpr unsigned face[]={0,XBOX_BUTTON_A,XBOX_BUTTON_X,XBOX_BUTTON_Y,XBOX_BUTTON_B};
    unsigned learned[std::size(names)],count=0;
    for (unsigned i=0;i<std::size(names);++i)
        if (*guest<unsigned>(0x16041e4+4*i)==1) learned[count++]=i;
    book.paper(false);
    book.heading(L"Book of Spells",196,52,245,.74f,red);
    // The spell script alphabet has no digits. Use the game's caption
    // font for the current and maximum magic values.
    book.heading(L"Magic",448,52,102,.74f,red);
    const auto magic=std::to_string(int(*guest<float>(0x16041c0)))+" / "+
                     std::to_string(int(*guest<float>(0x16041c4)));
    book.caption(magic,541,51,102,.73f);
    auto entry=[&](unsigned id,int x,int y,int span=235,bool dense=false) {
        book.heading(names[id],x,y,span,dense ? .49f : .59f,brown);
        const auto *combo=guest<unsigned>(0x1604320+52*id);
        unsigned n=combo[0];
        if (!n || n>5) return;
        for (unsigned t=1;t<=n;++t) {
            if (!combo[t] || combo[t]>=std::size(face)) continue;
            spellButton(book,face[combo[t]],x+(2*int(t)-int(n)-1)*18,
                        y+(dense ? 18 : 23),controller,dense ? 19 : 22);
        }
    };
    // Arcade's pickup handler casts scrolls (IDs 200 + spell) on
    // contact. Distinguish that stage effect from a learned combination.
    unsigned scroll=std::size(names);
    if (!count && !survival_active() && !boss_rush_active() && (*guest<unsigned>(0x165a08c)&1u)) {
        for (unsigned i=0;i<100;++i) {
            const unsigned slot=0x1620e24+i*0x104;
            const auto state=*guest<unsigned>(slot);
            if ((state!=1 && state!=2) || survival_is_drop(slot)) continue;
            unsigned id=*guest<uint16_t>(slot+0xec);
            if (id>=200 && id<200+std::size(names)) { scroll=id-200; break; }
        }
    }
    if (scroll<std::size(names)) {
        book.diagram(scroll,196,212,231,232);
        book.heading(L"Stage scroll",495,145,232,.60f,red);
        book.heading(names[scroll],495,197,245,.74f,brown);
        book.caption("Casts when you pick it up.",495,241,239,.66f);
    } else if (!count) {
        // A blank spell list should not show an unearned spell.
        book.glyph(L'*',196,204,112,97);
        book.heading(L"No spells learned",495,180,245,.64f,brown);
        if (survival_active()) {
            book.caption("Choose Knowby's Apprentice",495,219,249,.59f);
            book.caption("to learn a spell.",495,240,230,.59f);
        } else book.caption("Learned spells will appear here.",495,220,244,.57f);
    } else if (count==1) {
        book.diagram(learned[0],196,212,231,232);
        entry(learned[0],495,192);
    } else {
        // Keep every combination on the open spread. Give a lone spell
        // the page, then place drawings beside the inputs on busy pages.
        const unsigned split=(count+1)/2;
        for (unsigned i=0;i<count;++i) {
            const bool left=i<split;
            const int rows=int(left ? split : count-split);
            const int x=left ? 196 : 495;
            if (rows==1) {
                book.diagram(learned[i],x,174,216,178);
                entry(learned[i],x,302);
            } else {
                const int step=286/rows;
                const int y=217+(int(i%split)*2-rows+1)*step/2;
                const int side=std::min(84,step-6);
                const int margin=side+9;
                book.diagram(learned[i],x-119+side/2,y,side,std::min(100,step-6));
                entry(learned[i],x+margin/2,y-5,242-margin,rows>=4);
            }
        }
    }
    if (count) {
        book.caption("Hold",180,414,60,.69f,true);
        spellButton(book,XBOX_BUTTON_RTRIGGER,225,409,controller);
        book.caption("and enter the sequence",347,414,201,.69f,true);
    }
    int back=count ? 486 : 314;
    if (controller) book.art(DebugArt::cancel,back,398,22,22);
    else book.keycap(L"Esc",back-4,409,28);
    book.caption("Back",back+52,414,57,.69f,true);
    GdiFlush();
}
void paintSpells(uint32_t *pixels,int w,int h,bool controller,unsigned version) {
    static Volume book;
    const int ref=std::min(MulDiv(w,408,width),MulDiv(h,380,height));
    if (ref<48 || !book.resize(MulDiv(ref,width,432),height,ref)) return;
    if (!book.current || book.version!=version || book.pad!=controller) {
        spellList(book,controller);
        book.current=true; book.version=version; book.pad=controller;
    }
    showBook(book,pixels,w,h,PageInput::leadMs+PageInput::fadeMs);
}
}

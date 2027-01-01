// S-Mart Gamer, pp. 64-65. Layout uses the same 1600 x 900 trim as the
// standalone issue. Only the printed page, clippings and marker are baked.
namespace magazine {
using codes::View;
using codes::tips;
codes::Menu menu;
// Only the guest frontend can play its sound bank. Coalesce buffered input
// within a frame so a pasted word never starts eight voices simultaneously.
std::atomic<CodeSound> sound{CODE_SILENT};
enum Action { none, choose, leave, read, erase, submit, north, south, west, east,
              enterWord, setRow=100, setTip=200, setLetter=300, typeLetter=400 };
struct Hit { int l,t,r,b,action; };
std::vector<Hit> hits;
XBOX_GAMEPAD physical{};
unsigned held=0;
bool release=true;
int lineStep() { return menu.lines()>9 ? 38 : menu.lines()>7 ? 44 : 53; }
void execute(int action) {
    if (!action) return;
    auto &m=menu;
    const View old=m.view;
    const unsigned known=m.known;
    CodeSound cue=CODE_SILENT;
    switch (action) {
    case choose:cue=m.accept();break;
    case leave:cue=CODE_BACK;if(!m.back()) {visible=false;xbox_FramebufferMenuKeys(XBOX_MENU_KEYS_OFF);}break;
    case read:m.read();break;
    case erase:cue=m.erase();break;
    case submit:cue=m.submit();break;
    case north:cue=m.move(0,-1);break;
    case south:cue=m.move(0,1);break;
    case west:cue=m.move(-1,0);break;
    case east:cue=m.move(1,0);break;
    case enterWord:m.row=-1;cue=m.accept();break;
    default:
        if (action>=typeLetter && action<typeLetter+26) {
            cue=m.type(char('A'+action-typeLetter));
        } else if (action>=setLetter && action<=setLetter+27 && old==View::entry) {
            m.key=action-setLetter;m.typing=false;cue=m.accept();
        } else if (action>=setTip && action<setTip+codes::count && old==View::magazine) {
            m.tip=action-setTip;cue=m.accept();
        } else if (action>=setRow && action<setRow+codes::count && old==View::list) {
            m.row=action-setRow;cue=m.accept();
        }
    }
    if (known!=m.known) saveSetting(L"LearnedCodes",std::to_wstring(m.known));
    if (cheats.exchange(m.active)!=m.active && cheat_gameplay(m.active) && *guest<uint32_t>(0x163d21c)) {
        achievements_mark_assisted();
        survival_mark_cheats();
    }
    if (old!=m.view && (old==View::magazine || m.view==View::magazine)) {
        sound=CODE_SILENT;
        game_audio_page_turn(effectsVolume());
    } else if (cue!=CODE_SILENT) sound=cue;
    if (old!=m.view) hits.clear();
    ++revision;
}
void keyboard(unsigned k) {
    if (menu.view==View::entry && k>='A' && k<='Z') {execute(typeLetter+k-'A');return;}
    switch(k) {
    case VK_UP:execute(north);break;
    case VK_DOWN:execute(south);break;
    case VK_LEFT:execute(west);break;
    case VK_RIGHT:execute(east);break;
    case VK_ESCAPE:case 'X':execute(leave);break;
    case VK_BACK:execute(menu.view==View::entry ? erase : leave);break;
    case VK_TAB:execute(read);break;
    case VK_RETURN:execute(menu.view==View::entry ? submit : choose);break;
    case VK_SPACE:case 'Z':execute(choose);break;
    default:if(k>='A' && k<='Z' && menu.view==View::list) {execute(typeLetter+k-'A');}
    }
}
void input() {
    // The pad snapshot precedes keyboard emulation. Typing V, X, WASD,
    // etc. must not move the cursor or operate the menu a second time.
    const auto pad=physical;
    physical={};
    unsigned keys=pad.wButtons;
    for (int i=0;i<4;++i) if(pad.bAnalogButtons[i]>30) keys|=1u<<(16+i);
    int x=pad.sThumbLX,y=pad.sThumbLY;
    if (std::max(abs(x),abs(y))>((held&15)?8500:16000))
        keys|=abs(x)>abs(y)?(x<0?4:8):(y>0?1:2);
    unsigned edge=keys&~held;held=keys;
    if (release) {release=keys!=0;edge=0;}
    while (visible.load()) {
        unsigned key=xbox_FramebufferNextMenuKey();
        if (!key) break;
        keyboard(key);
    }
    if (!visible.load()) return;
    if (edge&(1u<<(16+XBOX_BUTTON_B))) execute(leave);
    else if (edge&(1u<<(16+XBOX_BUTTON_Y))) execute(read);
    else if (edge&(1u<<(16+XBOX_BUTTON_X))) execute(erase);
    else if (edge&XBOX_GAMEPAD_START) execute(submit);
    else if (edge&(1u<<(16+XBOX_BUTTON_A))) {menu.typing=false;execute(choose);}
    else if (edge&15) execute(edge&1?north:edge&2?south:edge&4?west:east);
    else if (const unsigned click=xbox_FramebufferTakeLeftClick()) {
        const unsigned client=xbox_FramebufferClientExtent();
        const float w=LOWORD(client),h=HIWORD(client);
        const auto size=recomp_display_size();
        const float scale=std::min(w/size.width,h/size.height)*std::min(size.width/1600.f,size.height/900.f);
        if(scale<=0) return;
        const int u=int((LOWORD(click)-.5f-w*.5f)/scale+800),v=int((HIWORD(click)-.5f-h*.5f)/scale+450);
        for(auto box:hits) if(u>=box.l && u<box.r && v>=box.t && v<box.b) {execute(box.action);break;}
    }
}
constexpr COLORREF cream=RGB(254,247,211),gold=RGB(255,226,116),red=RGB(255,145,114);
struct Issue : Panel {
    void text(const wchar_t *s,int l,int y,int r,int size,COLORREF color=cream,UINT align=DT_CENTER) {
        HFONT f=font(size,FW_BOLD,L"Book Antiqua");
        auto old=SelectObject(dc,f);
        int rows=size*3/2;
        if (color==gold) {
            for (int x:{-2,2}) for (int j:{-2,2})
                ink(s,l+x,y-rows/2+j,r+x,y+rows/2+j,f,RGB(117,67,11),align);
        }
        label(s,l,y-rows/2,r,rows,f,color,align);
        SelectObject(dc,old);DeleteObject(f);
    }
    bool piece(int x,int y,int u,int v,int wide,int tall) {
        return draw_magazine_piece(dc,px(x),px(y),px(wide),px(tall),u,v,wide,tall);
    }
    void printed() {
        if(!piece(0,0,0,0,1600,850)) {
            // A damaged optional image must not lock the player out of codes.
            text(L"S-Mart Gamer    /    May 2003",0,95,1600,48,gold);
            for(int i=0;i<codes::count;++i) {
                const int x=i<5?100:820,y=193+122*(i%5);
                std::wstring line(tips[i].word,tips[i].word+strlen(tips[i].word));
                text(tips[i].title,x,y,x+680,34,i==menu.tip?gold:cream);
                text(line.c_str(),x,y+42,x+680,28,i==menu.tip?gold:cream);
                hits.push_back({x,y-33,x+680,y+73,setTip+i});
            }
            return;
        }
        for (int i=0;i<codes::count;++i) {
            const int column=i/5,line=i%5;
            const int x=152+column*693+line,y=346+line*82-column*8;
            hits.push_back({x-25,y-33,x+618,y+48,setTip+i});
            if (menu.tip==i) {
                piece(546+line+column*693,313+line*82-column*8,2070+line*240,715+column*88,228,82);
                const int saved=SaveDC(dc);
                SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
                SetDCBrushColor(dc,RGB(181,20,30));
                POINT arrow[]={{px(x-22),px(y-13)},{px(x-6),px(y)},{px(x-23),px(y+13)}};
                Polygon(dc,arrow,3);RestoreDC(dc,saved);
            }
            if(menu.unlocked(i)) {
                auto stroke=CreatePen(PS_SOLID,std::max(1,px(4)),RGB(18,87,52));
                auto old=SelectObject(dc,stroke);
                POINT tick[]={{px(x-3),px(y+1)},{px(x+7),px(y+10)},{px(x+15),px(y-12)},{px(x+26),px(y-26)}};
                Polyline(dc,tick,4);SelectObject(dc,old);DeleteObject(stroke);
            }
        }
    }
    void index(bool assisted) {
        piece(112,197,1600,0,420,522);
        text(L"Read Magazine",95,726,560,28);
        hits.push_back({125,232,521,752,read});
        text(L"Cheat Codes",540,231,1410,51,gold);
        const int step=lineStep(),size=step<40?28:32;
        int y=303;
        for(int i=-1;i<codes::count;++i) {
            if(i>=0 && !menu.unlocked(i)) continue;
            const bool selected=i==menu.row;
            COLORREF color=selected?gold:cream;
            if(selected) art(DebugArt::cursor,i<0?815:583,y-16,37,31);
            if(i<0) text(L"Enter Code",570,y,1390,35,color);
            else {
                text(tips[i].title,632,y,1215,size,color,DT_LEFT);
                text(menu.on(i)?L"On":L"Off",1220,y,1328,size,selected?gold:menu.on(i)?RGB(185,236,132):cream,DT_RIGHT);
            }
            hits.push_back({570,y-step/2,1390,y+step/2,i<0?enterWord:setRow+i});
            y+=step;
        }
        if(!menu.known) {
            text(L"Need a password?",560,440,1400,31);
            text(L"Take a look at this month's S-Mart Gamer.",525,499,1435,26);
            text(L"Someone left it open to the cheats.",525,536,1435,26);
        }
        y=std::min(742,y+5);
        if(menu.message || menu.row>=0)
            text(menu.message?menu.message:tips[menu.row].effect,520,y,1440,26);
        const wchar_t *note=assisted ? L"Achievements off. Survival medals count as Cheated." :
            menu.row<0?L"":(tips[menu.row].flag&CHEAT_VISUAL)?L"Cosmetic only. Achievements stay on.":
            L"Disables achievements. Survival medals count as Cheated.";
        text(note,459,y+43,1501,22);
    }
    void entry() {
        text(L"Enter Code",0,259,1600,48,gold);
        if(menu.slip>=0) piece(1107,111,2020+380*(menu.slip%4),234*(menu.slip/4),380,234);
        for (int i=0;i<8;++i) {
            int x=555+i*70;
            if(i<int(menu.word.size())) {
                const wchar_t ch[]={wchar_t(menu.word[i]),0};
                text(ch,x-30,343,x+30,47);
            }
            rect(x-29,375,x+29,379,i==int(menu.word.size())?gold:RGB(177,171,132));
        }
        text(menu.bad?L"No dice. Check the spelling and try again.":menu.word.size()==8?L"Ready to submit.":
            controllerHints?L"Pick a letter, then submit.":L"Type the code or pick letters from the list.",
            0,414,1600,25,menu.bad?red:cream);
        for(int i=0;i<27;++i) {
            int x=456+(i%9)*86,y=497+(i/9)*77;
            const wchar_t letter[]={wchar_t('A'+i),0};
            text(i==26?L"Del":letter,x-42,y,x+42,i==26?31:41,!menu.typing && menu.key==i?gold:cream);
            hits.push_back({x-42,y-35,x+42,y+35,setLetter+i});
        }
        text(L"Enter",685,737,915,33,!menu.typing && menu.key==27?gold:cream);
        hits.push_back({685,705,915,769,submit});
    }
    void footer() {
        struct Prompt {const wchar_t *key,*caption; int span,action,w; DebugArt button;};
        Prompt prompts[7]{};int n=0,total=0;
        const bool pad=controllerHints;
        const int gap=menu.view==View::entry?34:49;
        HFONT face=font(27,FW_BOLD,L"Book Antiqua");
        auto old=SelectObject(dc,face);
        auto add=[&](const wchar_t *key,int span,const wchar_t *name,int action,DebugArt button=DebugArt::count){
            SIZE s{};GetTextExtentPoint32W(dc,name,int(wcslen(name)),&s);
            int w=MulDiv(s.cx,432,scaleWidth)+5;
            if(pad) span=button==DebugArt::count?48:39;
            prompts[n++]={key,name,span,action,w,button};
            total+=span+12+w+gap;
        };
        if(menu.view!=View::entry || pad) add(L"",menu.view==View::list?86:178,L"Choose",none);
        if(menu.view==View::magazine) add(L"Enter",76,menu.unlocked(menu.tip)?L"View cheat":L"Clip code",choose,DebugArt::accept);
        else if(menu.view==View::list) add(L"Enter",76,menu.row<0?L"Enter code":L"Toggle",choose,DebugArt::accept);
        else {
            if(!pad) add(L"A-Z",58,L"Type",none);
            add(L"Space",85,L"Select",choose,DebugArt::accept);
            add(L"Backspace",139,L"Erase",erase,DebugArt::faceX);
            add(L"Enter",76,L"Submit",submit);
        }
        if(menu.view!=View::magazine) add(L"Tab",59,L"Magazine",read,DebugArt::faceY);
        add(L"Esc",57,menu.view==View::magazine?(menu.prior==View::entry?L"Back to entry":L"Cheat menu"):L"Back",leave,DebugArt::cancel);
        int x=(1600-total+gap)/2;
        for(int i=0;i<n;++i) {
            const Prompt &p=prompts[i];
            if(pad) {
                if(p.button==DebugArt::count) padSymbol(x,824,48,p.action==submit);
                else art(p.button,x,829,39,39);
            } else if(!*p.key) {
                const wchar_t *arrows[]={L"↑",L"↓",L"←",L"→"};
                for(int j=0;j<(p.span+6)/46;++j) keycap(arrows[j],x+j*46,848,40,40);
            } else keycap(p.key,x,848,p.span,40);
            const int start=x;
            x+=p.span+12;
            label(p.caption,x,825,x+p.w,46,face,cream);
            if(p.action) hits.push_back({start,818,x+p.w,881,p.action});
            x+=p.w+gap;
        }
        SelectObject(dc,old);DeleteObject(face);
    }
    void draw(bool assisted) {
        hits.clear();
        rect(0,0,1600,900,RGB(1,8,3));
        art(DebugArt::fog,0,0,1600,900);
        if(menu.view==View::magazine) printed();
        else {
            art(DebugArt::logo,637,27,326,163);
            if(menu.view==View::list) index(assisted);
            else entry();
        }
        footer();
        GdiFlush();current=true;version=revision;
    }
};
void paint(uint32_t *pixels,int width,int height) {
    static Issue sheet;
    int scale=std::min(width*432/1600,height*432/900);
    if(scale<64 || !sheet.resize(MulDiv(1600,scale,432),900,scale)) return;
    if(!sheet.current || sheet.version!=revision)
        sheet.draw(cheat_gameplay(menu.active) || (*guest<uint32_t>(0x163d21c) && achievements_assisted()));
    const int x=(width-sheet.w)/2, y=(height-sheet.h)/2;
    std::fill_n(pixels,size_t(width)*height,0xff010603u);
    for(int i=0;i<sheet.h;++i) memcpy(pixels+(y+i)*width+x,sheet.bits+i*sheet.w,sheet.w*4);
}
}

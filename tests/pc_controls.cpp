#include "pc_controls.h"
#include "pc_editor.h"
#include "pad_caption.h"
#include "remap_icons.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace controls;
#define check(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

namespace {
Desktop desktop;
unsigned preset;
Screen screen=Screen::play;
int delta;
uint64_t ms;
bool pickerReady=true;
MouseMotion swipe{};
bool targetLocked=false;
void filter(const uint8_t *keys,XBOX_GAMEPAD *pad) {
    desktop.translate(keys,*pad,screen,preset,delta,ms,false,false,pickerReady,swipe,targetLocked);
    swipe={};
}
XBOX_GAMEPAD poll(int wheel=0) {
    XBOX_INPUT_STATE state{};
    delta=wheel;
    xbox_InputKeyboardState(&state);
    ms+=20;
    return state.Gamepad;
}
void tap(int vk,unsigned expected) {
    xbox_InputKeySet(vk,1);
    xbox_InputKeySet(vk,0); // Down and up in the same simulation interval.
    auto pad=poll();
    for (unsigned i=0;i<8;++i) check(pad.bAnalogButtons[i]==(i==expected ? 255 : 0));
    check(!poll().bAnalogButtons[expected]);
}
}

int main() {
    xbox_InputSetKeyboardFilter(filter);
    poll();
    for (preset=0;preset<3;++preset) {
        const auto a=actions(preset);
        tap(XBOX_VK_LBUTTON,XBOX_BUTTON_X);
        tap(XBOX_VK_RBUTTON,a.target);
        tap(XBOX_VK_MBUTTON,a.melee);
        tap('F',a.melee);
        tap('E',a.talk);
        tap('Q',a.cast);
        tap(XBOX_VK_SPACE,a.block);
        tap('1',a.leftWeapon);
        tap('2',a.rightWeapon);
        const char *names[]={"[","{","}","]","Black button","White button","Left trigger","Right trigger"};
        auto icon=[&](unsigned button) {
            char label[32];
            std::strcpy(label,names[button]);
            keyboard_preset(label,preset);
            return keyboard_tile(label[0]);
        };
        check(icon(a.target)==KEY_TARGET_ICON && icon(a.cast)==KEY_SPELL_ICON);
        check(icon(a.talk)==KEY_E_ICON && icon(a.block)==KEY_SPACE_ICON);
        check(icon(a.melee)==KEY_F_ICON && icon(XBOX_BUTTON_X)==KEY_FIRE_ICON);
        check(icon(a.leftWeapon)==KEY_WEAPON_1_ICON && icon(a.rightWeapon)==KEY_WEAPON_2_ICON);
        xbox_InputKeySet('Q',1);
        xbox_InputKeySet('Z',1);
        auto spell=poll();
        check(spell.bAnalogButtons[XBOX_BUTTON_A] && spell.bAnalogButtons[a.cast]);
        xbox_InputKeysClear();
        poll();
    }
    preset=0;
    xbox_InputKeySet('W',1);
    xbox_InputKeySet(XBOX_VK_LBUTTON,1);
    xbox_InputKeySet(XBOX_VK_RBUTTON,1);
    auto firing=poll(-120);
    check(firing.sThumbLY>32000 && firing.bAnalogButtons[XBOX_BUTTON_X]);
    check(firing.bAnalogButtons[XBOX_BUTTON_LTRIGGER] && !firing.sThumbRX);
    check(!firing.bAnalogButtons[XBOX_BUTTON_BLACK]);
    screen=Screen::book;
    auto interrupted=poll();
    check(!interrupted.bAnalogButtons[XBOX_BUTTON_A] && !interrupted.sThumbRX);
    screen=Screen::play;
    auto resumed=poll();
    check(!resumed.bAnalogButtons[XBOX_BUTTON_X] && !resumed.bAnalogButtons[XBOX_BUTTON_LTRIGGER]);
    check(resumed.sThumbLY>32000);
    xbox_InputKeysClear();
    check(!poll().sThumbLY);
    check(!poll(50).bAnalogButtons[XBOX_BUTTON_WHITE]);
    check(poll(70).bAnalogButtons[XBOX_BUTTON_WHITE]);
    check(poll(-120).bAnalogButtons[XBOX_BUTTON_WHITE]);
    check(!poll().bAnalogButtons[XBOX_BUTTON_BLACK]);
    poll();
    check(poll().bAnalogButtons[XBOX_BUTTON_WHITE]);
    screen=Screen::weapons;
    pickerReady=false;
    check(!poll().wButtons);
    ms+=900;
    check(!poll().wButtons);
    pickerReady=true;
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_DOWN);
    ms+=650;
    check(poll().bAnalogButtons[XBOX_BUTTON_B]);
    screen=Screen::play;
    poll();
    tap('2',XBOX_BUTTON_BLACK);
    screen=Screen::weapons;
    poll();
    check(poll(120).wButtons==XBOX_GAMEPAD_DPAD_UP);
    ms+=1000;
    check(!poll().bAnalogButtons[XBOX_BUTTON_B]);
    xbox_InputKeySet(XBOX_VK_LBUTTON,1);
    check(poll().bAnalogButtons[XBOX_BUTTON_B]);
    screen=Screen::play;
    check(!poll().bAnalogButtons[XBOX_BUTTON_X]);
    xbox_InputKeysClear(); poll();
    screen=Screen::inventory;
    poll();
    check(poll(-120).wButtons==XBOX_GAMEPAD_DPAD_RIGHT);
    tap(XBOX_VK_LBUTTON,XBOX_BUTTON_A);
    tap(XBOX_VK_ESCAPE,XBOX_BUTTON_B);
    screen=Screen::play;
    poll();
    xbox_InputKeySet(XBOX_VK_ESCAPE,1);
    check(poll().wButtons&XBOX_GAMEPAD_START);
    screen=Screen::pause;
    check(!poll().wButtons);
    xbox_InputKeysClear(); poll();
    tap(XBOX_VK_RETURN,XBOX_BUTTON_A);
    screen=Screen::museum;
    tap('E',XBOX_BUTTON_A);
    tap(XBOX_VK_LBUTTON,XBOX_BUTTON_A);
    xbox_InputKeySet('W',1);
    xbox_InputKeySet(XBOX_VK_SHIFT,1);
    check(poll().sThumbLY>9500 && poll().sThumbLY<12000);
    xbox_InputKeysClear();
    screen=Screen::play;
    poll();
    xbox_InputKeySet('M',1);
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_RIGHT);
    xbox_InputKeysClear();
    xbox_InputKeySet(XBOX_VK_TAB,1);
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_DOWN);
    xbox_InputKeySet(XBOX_VK_MENU,1);
    check(!poll().wButtons);
    auto m=motion(100,-50,100,false), half=motion(50,-25,200,true);
    check(m.yaw==.25f && m.down==-.125f);
    check(half.yaw==m.yaw && half.down==-m.down);
    xbox_InputKeysClear(); poll();
    // Same 26 rows as the launcher. Override movement with an arrow, move
    // lock to a thumb button, reverse the wheel and use W to interact.
    std::wstring profile=L"PC1";
    const wchar_t hex[]=L"0123456789ABCDEF";
    Bindings custom;
    custom.keys[unsigned(Bind::Forward)][0]=XBOX_VK_UP;
    custom.keys[unsigned(Bind::Interact)][0]='W';
    std::swap(custom.keys[unsigned(Bind::Target)][0],custom.keys[unsigned(Bind::Melee)][2]);
    std::swap(custom.keys[unsigned(Bind::Previous)],custom.keys[unsigned(Bind::Next)]);
    custom.keys[unsigned(Bind::Map)][0]='U';
    custom.keys[unsigned(Bind::SpellA)][0]='O';
    for (auto row:custom.keys) for (auto k:row) {
        profile+=hex[k>>4]; profile+=hex[k&15];
    }
    check(profile.size()==159 && custom.encode()==profile && Bindings::decode(profile).keys==custom.keys);
    {
        KeyEditor editor;
        Bindings map;
        bool covered[Bindings::count]{};
        for (int group=0;group<3;++group) {
            check(editor.point(22+132*group,65,true));
            check(editor.tab==group);
            for (int i=0;i<editor.rows();++i) {
                const auto index=unsigned(editor.action(i).id);
                check(index<Bindings::count && !covered[index]);
                covered[index]=true;
            }
        }
        for (bool action:covered) check(action);
        check(!editor.point(120,315,true));
        editor.group(0);
        check(editor.point(280,122,true) && editor.listening && editor.slot==1);
        check(!editor.point(350,145,false) && !editor.bind(map,wheelUp));
        check(editor.listening && editor.bind(map,'T') && !editor.listening);
        check(map[Bind::Forward][1]=='T' && editor.bind(map,0) && !map[Bind::Forward][1]);
        check(!editor.bind(map,'S') && map[Bind::Backward][0]=='S');
        editor.move(-1,0);
        check(!editor.bind(map,0) && !editor.bind(map,27) && !editor.bind(map,112));
        check(editor.bind(map,'S') && map[Bind::Forward][0]=='S' && map[Bind::Backward][0]=='W');
        editor.group(1);
        check(editor.bind(map,2) && map[Bind::Fire][0]==2 && map[Bind::Target][0]==1);
        check(editor.point(395,125,true) && editor.bind(map,4));
        check(!map[Bind::Melee][1] && map[Bind::Fire][2]==4);
        editor.move(1,6);
        check(!editor.bind(map,'W') && map[Bind::Backward][0]=='W');
        check(editor.bind(map,wheelDown) && map[Bind::Next][0]==wheelUp);
        check(Bindings::decode(map.encode()).keys==map.keys);
    }
    for (const auto &bad:{L"57",L"FA",L"00",L"70",L"XX"}) {
        auto corrupt=profile;
        corrupt.replace(3,2,bad);
        check(Bindings::decode(corrupt).keys==Bindings{}.keys);
    }
    desktop.configure(Bindings::decode(profile),true);
    xbox_InputKeySet('W',1);
    const auto talk=poll();
    check(!talk.sThumbLY && talk.bAnalogButtons[XBOX_BUTTON_Y]);
    xbox_InputKeysClear();
    xbox_InputKeySet(XBOX_VK_UP,1);
    const auto walk=poll();
    check(walk.sThumbLY>32000 && !walk.wButtons);
    xbox_InputKeysClear();poll();
    tap(XBOX_VK_RBUTTON,XBOX_BUTTON_A);
    tap('O',XBOX_BUTTON_A);
    xbox_InputKeySet('Z',1); xbox_InputKeySet('M',1);
    const auto unbound=poll();
    check(!unbound.bAnalogButtons[XBOX_BUTTON_A] && !unbound.wButtons);
    xbox_InputKeysClear();
    xbox_InputKeySet('U',1);
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_RIGHT);
    xbox_InputKeysClear();
    xbox_InputKeySet(XBOX_VK_XBUTTON1,1);
    swipe={1,0};
    check(!poll().sThumbRX); // movement before a lock
    targetLocked=true;
    check(!poll(120).sThumbRX); // Only flicks switch targets in this mode.
    swipe={.1f,.2f}; check(!poll().sThumbRX);
    ms+=150;
    swipe={.05f,0}; check(!poll().sThumbRX);
    swipe={.09f,0};
    auto right=poll();
    check(right.sThumbRX>32000 && right.bAnalogButtons[XBOX_BUTTON_LTRIGGER]);
    for(int i=0;i<12;++i) {
        swipe={.5f,0};
        const auto moving=poll();
        if(i>=2) check(!moving.sThumbRX);
    }
    ms+=140;
    swipe={-.3f,0}; check(poll().sThumbRX<-32000);
    targetLocked=false;
    check(!poll().sThumbRX);
    xbox_InputKeysClear();poll();
    desktop.configure(custom,false);
    targetLocked=true;
    xbox_InputKeySet(XBOX_VK_XBUTTON1,1);
    swipe={.5f,0}; check(!poll().sThumbRX);
    swipe={-.5f,0};
    check(poll(120).sThumbRX>32000); // A simultaneous flick cannot override wheel mode.
    xbox_InputKeysClear(); poll();
    check(poll(-120).bAnalogButtons[XBOX_BUTTON_WHITE]);
    screen=Screen::weapons;
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_UP);
    ms+=60;
    check(!poll(-120).wButtons);
    ms+=40;
    check(poll().wButtons==XBOX_GAMEPAD_DPAD_UP);
    screen=Screen::menu;
    poll();
    tap('Z',XBOX_BUTTON_A); // menu selection is independent of spell input
    return 0;
}

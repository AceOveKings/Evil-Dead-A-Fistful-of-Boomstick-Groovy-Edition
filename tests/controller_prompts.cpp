#include "controller_reports.h"
#include "menu_input.h"
#include "pad_art.h"
#include "pad_caption.h"
#include "remap_icons.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define check(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d failed: %s\n",__LINE__,#expr); return 1; } } while(0)
int main() {
    using namespace controllers;
    char keys[128]="Press START button to continue or ] to erase letter";
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"Press \016 to continue or \004 to erase letter"));
    strcpy(keys,"Press [ to select or { to go back");
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"Press \001 to select or \002 to go back"));
    strcpy(keys,"Press left and right on the directional pad to change page");
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"\007\010 Change page"));
    strcpy(keys,"Press the > to change weapons");
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"Press \013 or \014 to change weapons"));
    strcpy(keys,"White button");
    keyboard_preset(keys,0);
    check(!strcmp(keys,"\013") && keyboard_tile(keys[0])==KEY_WEAPON_1_ICON);
    strcpy(keys,"}");
    keyboard_preset(keys,0);
    check(!strcmp(keys,"\033") && keyboard_tile(keys[0])==KEY_FIRE_ICON);
    strcpy(keys,"Press [ to fire the shotgun");
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"Press \033 to fire the shotgun"));
    strcpy(keys,"Press the Select button when the Blue icon appears to Use an Inventory Item");
    keyboard_caption(keys,sizeof keys);
    check(keyboard_tile((unsigned char)keys[6])==KEY_INVENTORY_ICON);
    strcpy(keys,"Assign [ to");
    keyboard_caption(keys,sizeof keys);
    check(!strcmp(keys,"Assign [ to"));
    bool occupied[REMAP_ICON_COLUMNS*REMAP_ICON_COLUMNS]{};
    for (unsigned ch=0; ch<256; ++ch) {
        const int tile=keyboard_tile(ch);
        if (tile<0) continue;
        const int n=keyboard_cells(ch);
        check(tile>REMAP_DPAD_ICON && tile+n<=REMAP_ICON_COLUMNS*REMAP_ICON_COLUMNS);
        check(tile%REMAP_ICON_COLUMNS+n<=REMAP_ICON_COLUMNS);
        for (int j=0;j<n;++j) {
            check(!occupied[tile+j]);
            occupied[tile+j]=true;
        }
    }
    check(family(0x54c,0x5c4)==PAD_DS4 && family(0x54c,0x9cc)==PAD_DS4);
    check(family(0x54c,0xce6)==PAD_DUALSENSE && family(0x54c,0xdf2)==PAD_DUALSENSE);
    check(!family(0x45e,0xce6) && !family(0x54c,0x1234));
    struct Sample { int kind, id, length, skip, pressed, triggers; };
    const Sample formats[]={
        {PAD_DS4,1,64,1,5,8},{PAD_DS4,1,10,1,5,8},{PAD_DS4,17,78,3,7,10},
        {PAD_DUALSENSE,1,64,1,8,5},{PAD_DUALSENSE,1,10,1,5,8},{PAD_DUALSENSE,49,78,2,9,6}
    };
    for (const auto &f:formats) {
        BYTE p[78]{};
        p[0]=BYTE(f.id);
        p[f.skip]=0; p[f.skip+1]=255; p[f.skip+2]=127; p[f.skip+3]=128;
        p[f.triggers]=42; p[f.triggers+1]=253;
        XINPUT_GAMEPAD pad{};
        const WORD faces[]={0x4000,0x1000,0x2000,0x8000};
        for (int i=0;i<4;i++) {
            p[f.pressed]=BYTE((16<<i)|8);
            check(decode(f.kind,p,f.length,pad));
            check(pad.wButtons==faces[i]);
            check(pad.sThumbLX==-32768 && pad.sThumbLY==-32768 && !pad.sThumbRX && !pad.sThumbRY);
            check(pad.bLeftTrigger==42 && pad.bRightTrigger==253);
        }
        // A stick held through pause and through a quick page must work
        // without another neutral report, even after a late screen refresh.
        controls::MenuStick stick{XBOX_GAMEPAD_DPAD_LEFT,true};
        check(stick.route(3,false,false,false)==3 && stick.direction && stick.waitForCenter);
        check(stick.route(3,true,false,false)==0 && !stick.direction && !stick.waitForCenter);
        for (int mode : {0,1,2,3}) {
            stick={XBOX_GAMEPAD_DPAD_DOWN,true};
            check(stick.route(mode,false,true,false)==mode && stick.waitForCenter);
            check(!stick.route(mode,false,false,true) && !stick.direction && !stick.waitForCenter);
        }
        XBOX_GAMEPAD game{};
        game.sThumbLX=pad.sThumbLX; game.sThumbLY=pad.sThumbLY;
        game.sThumbRX=18000; game.wButtons=XBOX_GAMEPAD_START;
        game.bAnalogButtons[XBOX_BUTTON_B]=255;
        controls::consumeMenuInput(game,true);
        check(!game.wButtons && !game.bAnalogButtons[XBOX_BUTTON_B]);
        check(game.sThumbLX==-32768 && game.sThumbLY==-32768 && game.sThumbRX==18000);
        controls::consumeMenuInput(game,false);
        check(!game.sThumbLX && !game.sThumbLY && !game.sThumbRX);
        p[f.pressed]=1;
        p[f.pressed+1]=0xf3;
        check(decode(f.kind,p,f.length,pad) && pad.wButtons==0x3f9);
        p[f.pressed]=15;
        check(!decode(f.kind,p,f.length,pad));
        check(!decode(f.kind,p,8,pad));
        p[0]=0x7e;check(!decode(f.kind,p,f.length,pad));
    }
    Selection active;
    Device pads[2]{};
    XINPUT_STATE output{};
    auto read=[&](int now){return active.read(pads,2,now,output);};
    check(!read(1));
    pads[0].kind=PAD_XBOX;
    pads[1].kind=PAD_DUALSENSE;
    check(read(5)==PAD_XBOX);
    pads[1].pad.wButtons=0x1000;
    check(read(22)==PAD_DUALSENSE && output.Gamepad.wButtons==0x1000);
    pads[0].pad.wButtons=0x1000; // mirrored input
    check(read(48)==PAD_DUALSENSE);
    pads[0].pad.wButtons=0;
    pads[0].pad.sThumbLX=3050;
    check(read(100)==PAD_DUALSENSE);
    pads[0].pad.wButtons=0x2000;
    check(read(220)==PAD_XBOX && output.Gamepad.wButtons==0x2000);
    pads[1].pad.wButtons=0;
    check(read(222)==PAD_XBOX);
    pads[1].pad.bLeftTrigger=128;
    check(read(255)==PAD_DUALSENSE && output.Gamepad.bLeftTrigger==128);
    pads[1]={};
    check(read(256)==PAD_XBOX);
    pads[0]={};
    check(!read(260) && !output.Gamepad.wButtons);
    char text[256]="Press START";
    pad_caption(text,sizeof text,PAD_DS4);
    check(!strcmp(text,"Press OPTIONS"));
    strcpy(text,"Press START button to continue or ] to erase letter");
    pad_caption(text,sizeof text,PAD_DUALSENSE);
    check(!strcmp(text,"Press Options to continue or ] to erase letter"));
    strcpy(text,"Assign \x16 Back to");
    pad_caption(text,sizeof text,PAD_DUALSENSE);
    check(!strcmp(text,"Assign \x16 Create to"));
    pad_caption(text,sizeof text,PAD_XBOX);
    check(!strcmp(text,"Assign \x16 Back to"));
    strcpy(text,"Start a new game");pad_caption(text,sizeof text,PAD_DS4);
    check(!strcmp(text,"Start a new game"));
    std::vector<uint32_t> px(pad_art::side*pad_art::side);
    for (int i=0;i<4;++i) {
        pad_art::face(px.data(),i,true);
        check(!px.front() && !px.back());
        unsigned ink=0;
        for (auto v:px) if ((v&255)>170 || ((v>>16)&255)>170) ++ink;
        check(ink>800 && ink<4000);
    }
    std::puts("PASS wired / wireless reports, menu resume, switching, captions and symbols");
}

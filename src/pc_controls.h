#pragma once
#include "input/keyboard.h"
#include "pc_bindings.h"
#include <algorithm>
#include <cmath>

namespace controls {
enum class Screen { menu, pause, play, museum, exhibit, book, overlay, notebook, movie, codes, weapons, inventory };

// The guest changes which physical button performs an action when the player
// changes controller presets. Desktop actions stay in the same place.
struct Actions {
    unsigned melee, block, talk, target, cast, leftWeapon, rightWeapon;
};
constexpr Actions actions(unsigned preset) {
    using A=Actions;
    return preset==1 ? A{XBOX_BUTTON_A,XBOX_BUTTON_BLACK,XBOX_BUTTON_WHITE,
                         XBOX_BUTTON_LTRIGGER,XBOX_BUTTON_RTRIGGER,XBOX_BUTTON_Y,XBOX_BUTTON_B}
         : preset==2 ? A{XBOX_BUTTON_B,XBOX_BUTTON_A,XBOX_BUTTON_Y,
                         XBOX_BUTTON_RTRIGGER,XBOX_BUTTON_LTRIGGER,XBOX_BUTTON_WHITE,XBOX_BUTTON_BLACK}
                     : A{XBOX_BUTTON_A,XBOX_BUTTON_B,XBOX_BUTTON_Y,
                         XBOX_BUTTON_LTRIGGER,XBOX_BUTTON_RTRIGGER,XBOX_BUTTON_WHITE,XBOX_BUTTON_BLACK};
}

struct MouseMotion { float yaw, down; };
inline MouseMotion motion(int dx,int dy,int percent,bool invert) {
    const float sensitivity=.0025f*(percent*.01f);
    return {dx*sensitivity,dy*(invert ? -sensitivity : sensitivity)};
}

// Preserve high-resolution wheel fractions. Give each notch a down and up
// interval, even when a single simulation tick polls the keyboard repeatedly.
struct Wheel {
    int remainder=0, pulse=0;
    uint64_t next=0;
    int update(int delta,uint64_t ms,bool ready=true) {
        remainder=std::min(480,std::max(-480,remainder+std::min(480,std::max(-480,delta))));
        if (!ready && !pulse) return 0;
        if (ms>=next) {
            if (pulse) { pulse=0; next=ms+34; }
            else if (std::abs(remainder)>=120) {
                pulse=remainder>0 ? 1 : -1;
                remainder-=120*pulse;
                next=ms+40;
            }
        }
        return pulse;
    }
};

struct Desktop {
    Screen previous=Screen::menu;
    Bindings bindings;
    MouseFlick gesture;
    bool flickEnabled=true, usingAction=false;
    Wheel wheel, picker;
    uint8_t held[256]{}, blocked[256]{};
    bool locked=false;
    int firstStep=0;
    uint64_t wheelDeadline=0;

    void configure(const Bindings &map,bool flick) {
        bindings=map;
        flickEnabled=flick;
        gesture={}; wheel={}; picker={};
        firstStep=0; wheelDeadline=0;
        for (unsigned i=0;i<256;++i) blocked[i]=held[i];
    }

    void translate(const uint8_t *key,XBOX_GAMEPAD &pad,Screen screen,unsigned preset,
                   int scroll,uint64_t ms,bool quickMap=false,bool quickBook=false,
                   bool pickerReady=true,MouseMotion swipe={},bool targetLocked=false) {
        // Ignore a click or a pause key held across a screen change until it
        // comes up. Walking can resume immediately, including a held W.
        const bool changed=screen!=previous;
        if (changed) {
            // Send the first wheel step once the left-hand picker is open.
            const bool cycling=previous==Screen::play && screen==Screen::weapons &&
                               firstStep && ms<wheelDeadline;
            // Replay a logical direction even if the player swapped wheel
            // directions or uses keyboard buttons to select weapons.
            picker={};
            if (cycling) picker.remainder=firstStep*120;
            scroll=cycling ? wheel.remainder+scroll : 0;
            wheel={}; gesture={};
            if (!cycling) wheelDeadline=0;
            firstStep=0;
        }
        for (unsigned i=0;i<256;++i) {
            blocked[i]=key[i] && (blocked[i] || (changed && held[i]));
            held[i]=key[i];
        }
        previous=screen;
        auto down=[&](int vk) {return key[vk] && !blocked[vk];};
        int notch=0;
        auto bound=[&](Bind action,bool allowHeld=false) {
            for (unsigned vk:bindings[action]) {
                if (!vk || (vk==XBOX_VK_TAB && key[XBOX_VK_MENU])) continue;
                if (vk==wheelUp || vk==wheelDown) {
                    if (notch==(vk==wheelUp ? 1 : -1)) return true;
                } else if (down(vk) || (allowHeld && key[vk])) return true;
            }
            return false;
        };
        auto press=[&](unsigned button){ pad.bAnalogButtons[button]=255; };
        const bool play=screen==Screen::play, museum=screen==Screen::museum;
        const bool aim=play && bound(Bind::Target);
        if (aim!=locked) { wheel={}; locked=aim; }
        const int replay=picker.update(0,ms,pickerReady);
        // Leave a neutral interval after replaying a queued step. Two
        // consecutive presses without a release look like one to the game.
        notch=wheel.update(scroll,ms,pickerReady && !replay && ms>=picker.next);
        usingAction=play && bound(Bind::Interact);
        const int step=replay ? replay : int(bound(Bind::Previous))-int(bound(Bind::Next));
        const int flick=gesture.update(aim && targetLocked && flickEnabled,swipe.yaw,swipe.down,ms);
        if (!down(XBOX_VK_RETURN)) pad.wButtons&=~XBOX_GAMEPAD_START;
        if (screen==Screen::weapons || screen==Screen::inventory) {
            const bool weapons=screen==Screen::weapons;
            // A held walk key must not scroll the list.
            pad={};
            if (down(XBOX_VK_UP)) pad.wButtons|=XBOX_GAMEPAD_DPAD_UP;
            if (down(XBOX_VK_DOWN)) pad.wButtons|=XBOX_GAMEPAD_DPAD_DOWN;
            if (down(XBOX_VK_LEFT)) pad.wButtons|=XBOX_GAMEPAD_DPAD_LEFT;
            if (down(XBOX_VK_RIGHT)) pad.wButtons|=XBOX_GAMEPAD_DPAD_RIGHT;
            if (pad.wButtons || bound(Bind::LeftHand) || bound(Bind::RightHand)) wheelDeadline=0;
            if (!pickerReady && wheelDeadline) wheelDeadline=ms+550;
            if (weapons ? step : notch) {
                if (weapons) pad.wButtons|=step>0 ? XBOX_GAMEPAD_DPAD_UP : XBOX_GAMEPAD_DPAD_DOWN;
                else pad.wButtons|=notch>0 ? XBOX_GAMEPAD_DPAD_LEFT : XBOX_GAMEPAD_DPAD_RIGHT;
                if (wheelDeadline) wheelDeadline=ms+550;
            }
            const bool select=down(XBOX_VK_RETURN) || down(XBOX_VK_LBUTTON) || bound(Bind::Interact);
            // The weapon selector equips on B. The inventory uses A.
            if (weapons && step) return;
            if (down(XBOX_VK_ESCAPE) || down(XBOX_VK_RBUTTON) || down('X') ||
                (weapons && (select || (wheelDeadline && ms>=wheelDeadline))) ||
                (!weapons && bound(Bind::Inventory))) press(XBOX_BUTTON_B);
            else if (down('Z') || (select && !weapons)) press(XBOX_BUTTON_A);
            else if (weapons && bound(Bind::LeftHand)) press(actions(preset).leftWeapon);
            else if (weapons && bound(Bind::RightHand)) press(actions(preset).rightWeapon);
            return;
        }
        if (play || museum) {
            // Rebuild the desktop contribution before it is merged with
            // physical controllers. No legacy axis may survive a rebind.
            pad={};
            auto spare=[&](unsigned vk) {
                if (!down(vk)) return false;
                for (const auto &row:bindings.keys) for (unsigned v:row) if (v==vk) return false;
                return true;
            };
            if (spare(XBOX_VK_UP)) pad.wButtons|=XBOX_GAMEPAD_DPAD_UP;
            if (spare(XBOX_VK_DOWN)) pad.wButtons|=XBOX_GAMEPAD_DPAD_DOWN;
            if (spare(XBOX_VK_LEFT)) pad.wButtons|=XBOX_GAMEPAD_DPAD_LEFT;
            if (spare(XBOX_VK_RIGHT)) pad.wButtons|=XBOX_GAMEPAD_DPAD_RIGHT;
            if (spare(XBOX_VK_CONTROL)) pad.wButtons|=XBOX_GAMEPAD_RIGHT_THUMB;
            const int speed=bound(Bind::Walk,true) ? 32767/3 : 32767;
            pad.sThumbLX=short(speed*(bound(Bind::Right,true)-bound(Bind::Left,true)));
            pad.sThumbLY=short(speed*(bound(Bind::Forward,true)-bound(Bind::Backward,true)));
            pad.sThumbRX=short(32767*(bound(Bind::LookRight)-bound(Bind::LookLeft)));
            pad.sThumbRY=short(32767*(bound(Bind::LookUp)-bound(Bind::LookDown)));
            if (down(XBOX_VK_ESCAPE) || down(XBOX_VK_RETURN)) pad.wButtons|=XBOX_GAMEPAD_START;
            if (museum) {
                if (bound(Bind::Interact) || bound(Bind::SpellA) || bound(Bind::Fire) || spare(117)) // F6
                    press(XBOX_BUTTON_A);
                return;
            }
            const auto a=actions(preset);
            if (aim) {
                press(a.target);
                const int change=flickEnabled ? flick : -step;
                if (change) pad.sThumbRX=short(32767*change);
            }
            if (bound(Bind::Cast)) press(a.cast);
            if (bound(Bind::Fire)) press(XBOX_BUTTON_X);
            if (bound(Bind::Melee)) press(a.melee);
            if (bound(Bind::Block)) press(a.block);
            if (usingAction) press(a.talk);
            if (bound(Bind::Inventory)) pad.wButtons|=XBOX_GAMEPAD_BACK;
            if (bound(Bind::LeftHand) || bound(Bind::RightHand)) {
                firstStep=0;
                press(bound(Bind::LeftHand) ? a.leftWeapon : a.rightWeapon);
            } else if (!aim && step) {
                firstStep=step;
                wheelDeadline=ms+800;
                press(a.leftWeapon);
            }
            if (bound(Bind::Map)) pad.wButtons|=XBOX_GAMEPAD_DPAD_RIGHT;
            if (bound(Bind::Spells)) pad.wButtons|=XBOX_GAMEPAD_DPAD_DOWN;
            // Spell recipes are sequences of literal face buttons.
            if (bound(Bind::SpellA)) press(XBOX_BUTTON_A);
            if (bound(Bind::SpellB)) press(XBOX_BUTTON_B);
            if (bound(Bind::SpellX)) press(XBOX_BUTTON_X);
            if (bound(Bind::SpellY)) press(XBOX_BUTTON_Y);
            return;
        }
        if (screen==Screen::codes || screen==Screen::movie) return;
        if (screen==Screen::exhibit) {
            if (notch) pad.sThumbLY=short(32767*notch);
            if (down(XBOX_VK_RBUTTON)) press(XBOX_BUTTON_B);
            return;
        }
        if (screen==Screen::overlay || screen==Screen::book || screen==Screen::notebook) {
            if (quickMap && bound(Bind::Map,true)) {
                pad={}; pad.wButtons=XBOX_GAMEPAD_DPAD_RIGHT; return;
            }
            if ((quickBook || screen==Screen::notebook) && bound(Bind::Spells,true)) {
                pad={}; pad.wButtons=XBOX_GAMEPAD_DPAD_DOWN; return;
            }
            if (down(XBOX_VK_LBUTTON)) press(XBOX_BUTTON_A);
        }
        if (notch) {
            if (screen==Screen::notebook || screen==Screen::book)
                pad.wButtons|=notch>0 ? XBOX_GAMEPAD_DPAD_LEFT : XBOX_GAMEPAD_DPAD_RIGHT;
            else if (!quickMap && !quickBook)
                pad.wButtons|=notch>0 ? XBOX_GAMEPAD_DPAD_UP : XBOX_GAMEPAD_DPAD_DOWN;
        }
        if (screen==Screen::pause && (down(XBOX_VK_ESCAPE) || down(XBOX_VK_RBUTTON)))
            pad.wButtons|=XBOX_GAMEPAD_START;
        else if (down(XBOX_VK_ESCAPE) || down(XBOX_VK_RBUTTON)) press(XBOX_BUTTON_B);
        if ((screen==Screen::pause || screen==Screen::notebook) && down(XBOX_VK_RETURN)) {
            pad.wButtons&=~XBOX_GAMEPAD_START;
            press(XBOX_BUTTON_A);
        }
    }
};
}

#pragma once
#include <windows.h>
#include <xinput.h>
#include <cstdint>
#include <cstring>
#include "controller_input.h"

namespace controllers {
inline int family(unsigned vendor, unsigned product) {
    if (vendor != 0x054c) return PAD_NONE;
    switch (product) {
    case 0x05c4: case 0x09cc: case 0x0ba0: return PAD_DS4;
    case 0x0ce6: case 0x0df2: return PAD_DUALSENSE; // Includes Edge
    default: return PAD_NONE;
    }
}

inline SHORT axis(unsigned n) {
    // Leave the two midpoint values neutral without rescaling the game's dead zone.
    return SHORT(n < 127 ? -int((127-n)*32768/127) : n > 128 ? int((n-128)*32767/127) : 0);
}

inline bool decode(int kind,const BYTE *report,unsigned length,XINPUT_GAMEPAD &pad) {
    if (!report || length<10 || (kind!=PAD_DS4 && kind!=PAD_DUALSENSE)) return false;
    // On Bluetooth both pads can expose a short, DS4-compatible report before
    // a client requests enhanced reports. Rumble can trigger that transition.
    unsigned offset=1;
    bool enhanced=false;
    if (report[0]==1) enhanced=kind==PAD_DUALSENSE && length==64;
    else if (report[0]==0x11 && kind==PAD_DS4) offset=3;
    else if (report[0]==0x31 && kind==PAD_DUALSENSE) { offset=2; enhanced=true; }
    else return false;
    if (length<offset+9) return false;
    const BYTE *s=report+offset;
    BYTE face=s[enhanced?7:4], side=s[enhanced?8:5];
    static constexpr WORD hat[]={1,9,8,10,2,6,4,5,0};
    if ((face&15)>8) return false;
    WORD mask=hat[face&15];
    if (face&0x20) mask|=XINPUT_GAMEPAD_A;  // Cross
    if (face&0x40) mask|=XINPUT_GAMEPAD_B;  // Circle
    if (face&0x10) mask|=XINPUT_GAMEPAD_X;  // Square
    if (face&0x80) mask|=XINPUT_GAMEPAD_Y;  // Triangle
    if (side&1) mask|=XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (side&2) mask|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (side&16) mask|=XINPUT_GAMEPAD_BACK; // Share / Create
    if (side&32) mask|=XINPUT_GAMEPAD_START;
    if (side&64) mask|=XINPUT_GAMEPAD_LEFT_THUMB;
    if (side&128) mask|=XINPUT_GAMEPAD_RIGHT_THUMB;
    pad={mask,s[enhanced?4:7],s[enhanced?5:8],axis(s[0]),axis(255-s[1]),axis(s[2]),axis(255-s[3])};
    return true;
}

// Use edges, not the packet counter. Gyro samples, drift, a held button and a
// release on the idle controller must never take control from the active pad.
inline unsigned activity(const XINPUT_GAMEPAD &p) {
    unsigned bits=p.wButtons;
    if (p.bLeftTrigger>30) bits|=1u<<16;
    if (p.bRightTrigger>30) bits|=1u<<17;
    int bit=18;
    const short axes[]={p.sThumbLX,p.sThumbLY,p.sThumbRX,p.sThumbRY};
    for (int axis:axes) {
        if (axis>10000) bits|=1u<<bit;
        if (axis< -10000) bits|=2u<<bit;
        bit+=2;
    }
    return bits;
}

struct Device {
    int kind=PAD_NONE;
    XINPUT_GAMEPAD pad{};
    unsigned previous=0;
};
struct Selection {
    int selected=-1;
    unsigned packet=0;
    XINPUT_GAMEPAD previous{};
    unsigned lastSonyPress=0;
    ULONGLONG lastSonyTime=0;
    int read(Device *devices,int count,ULONGLONG now,XINPUT_STATE &state) {
        int next=(selected>=0 && selected<count && devices[selected].kind)?selected:-1;
        int xbox=-1,sony=-1;
        for (int i=0;i<count;i++) {
            auto &d=devices[i];
            if (!d.kind) { d.previous=0; continue; }
            if (next<0) next=i;
            unsigned current=activity(d.pad), fresh=current & ~d.previous;
            d.previous=current;
            if (!fresh) continue;
            if (d.kind==PAD_XBOX) xbox=i;
            else { sony=i; lastSonyPress=current; lastSonyTime=now; }
        }
        // Some wrappers expose both a real HID pad and an XInput mirror.
        // Prefer physical data when the same input arrives through both paths.
        if (sony>=0) next=sony;
        else if (xbox>=0 && !(next>=0 && devices[next].kind>=PAD_DS4 &&
            now-lastSonyTime<100 && (lastSonyPress&devices[xbox].previous))) next=xbox;
        XINPUT_GAMEPAD value=next<0?XINPUT_GAMEPAD{}:devices[next].pad;
        if (selected!=next || std::memcmp(&previous,&value,sizeof value)) ++packet;
        selected=next;
        previous=value;
        state={packet,value};
        return next<0 ? PAD_NONE : devices[next].kind;
    }
};
}

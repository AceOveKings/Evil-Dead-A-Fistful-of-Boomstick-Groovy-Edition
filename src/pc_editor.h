#pragma once
#include "pc_bindings.h"

namespace controls {
// Panel coordinates are in the same 432 x 389 space as the F2 guide.
// Keep the button rectangles and visible action order shared with hit testing.
struct KeyEditor {
    struct Action { Bind id; const wchar_t *name; };
    static constexpr Action actions[]={
        {Bind::Forward,L"Move forward"}, {Bind::Backward,L"Move backward"},
        {Bind::Left,L"Move left"}, {Bind::Right,L"Move right"}, {Bind::Walk,L"Walk"},
        {Bind::LookUp,L"Look up"}, {Bind::LookDown,L"Look down"},
        {Bind::LookLeft,L"Look left"}, {Bind::LookRight,L"Look right"},
        {Bind::Fire,L"Fire"}, {Bind::Target,L"Lock on"}, {Bind::Melee,L"Melee attack"},
        {Bind::Block,L"Block"}, {Bind::LeftHand,L"Left-hand weapon"},
        {Bind::RightHand,L"Right-hand weapon"}, {Bind::Previous,L"Previous weapon"},
        {Bind::Next,L"Next weapon"}, {Bind::Interact,L"Talk or inspect"},
        {Bind::Inventory,L"Inventory"}, {Bind::Map,L"Map"}, {Bind::Spells,L"Spell book"},
        {Bind::Cast,L"Cast spell"}, {Bind::SpellA,L"Spell input A"}, {Bind::SpellB,L"Spell input B"},
        {Bind::SpellX,L"Spell input X"}, {Bind::SpellY,L"Spell input Y"}
    };
    static_assert(sizeof actions/sizeof actions[0]==Bindings::count);
    static constexpr int top=111, line=23, keysLeft=191, cell=74, tabsLeft=18, tabWidth=132;
    int tab=0, row=0, slot=0;
    bool listening=false;
    const wchar_t *note=nullptr;

    int rows() const { return tab==2 ? 8 : 9; }
    const Action &action(int index) const { return actions[tab*9+index]; }
    void group(int next) {
        tab=(next+3)%3;
        row=0;
        note=nullptr;
    }
    void move(int dx,int dy) {
        row=(row+dy+rows())%rows();
        slot=(slot+dx+3)%3;
        note=nullptr;
    }
    bool point(int x,int y,bool click) {
        if (listening || x<tabsLeft || x>=tabsLeft+3*tabWidth) return false;
        if (click && y>=59 && y<86) {
            group((x-tabsLeft)/tabWidth);
            return true;
        }
        if (y<top || y>=top+line*rows()) return false;
        const int r=(y-top)/line, c=x<keysLeft ? 0 : (x-keysLeft)/cell;
        if (c>=3 || (!click && r==row && c==slot)) return false;
        row=r; slot=c; listening=click; note=nullptr;
        return true;
    }
    bool bind(Bindings &map,unsigned key) {
        using Result=Bindings::Result;
        const auto result=map.assign(action(row).id,slot,key);
        switch (result) {
            case Result::required: note=L"Primary keys need a replacement."; return false;
            case Result::reserved: note=key==wheelUp || key==wheelDown ?
                L"Use a key or mouse button for this action." : L"Reserved key. Choose another input."; return false;
            case Result::conflict: note=L"Already in use. Try swapping primary keys."; return false;
            case Result::swapped: note=L"Bindings swapped and saved."; break;
            default: note=key ? L"Binding saved." : L"Binding cleared."; break;
        }
        listening=false;
        return true;
    }
};
}

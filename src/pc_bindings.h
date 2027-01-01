#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <cmath>

namespace controls {
// Same PC1 order as launcher/DesktopBindings.cs. Slots store virtual-key
// codes, with two values reserved for signed wheel steps.
enum class Bind : unsigned {
    Forward, Backward, Left, Right, Walk, Fire, Target, Melee, Block,
    LookUp, LookDown, LookLeft, LookRight, Interact, Inventory, LeftHand,
    RightHand, Previous, Next, Map, Spells, Cast, SpellA, SpellB, SpellX, SpellY, Count
};
constexpr unsigned wheelUp=250, wheelDown=251;
struct Bindings {
    static constexpr unsigned count=unsigned(Bind::Count);
    using Row=std::array<uint8_t,3>;
    std::array<Row,count> keys{{
        {'W',104}, {'S',98}, {'A',100}, {'D',102}, {16},
        {1}, {2}, {'F',4,5}, {32,6}, {'I'}, {'K'}, {'J'}, {'L'},
        {'E'}, {'R',8}, {'1'}, {'2'}, {wheelUp}, {wheelDown},
        {'M'}, {9}, {'Q','3'}, {'Z'}, {'X'}, {'C'}, {'V'}
    }};
    const Row &operator[](Bind action) const {return keys[unsigned(action)];}
    std::wstring encode() const {
        constexpr wchar_t hex[]=L"0123456789ABCDEF";
        std::wstring value=L"PC1";
        for (const auto &row:keys) for (auto key:row) {
            value+=hex[key>>4];
            value+=hex[key&15];
        }
        return value;
    }
    static bool valid(unsigned row,unsigned vk) {
        if (vk==wheelUp || vk==wheelDown)
            return row==unsigned(Bind::Fire) || row==unsigned(Bind::Melee) ||
                   (row>=unsigned(Bind::Interact) && row<=unsigned(Bind::Spells));
        return vk==1 || vk==2 || (vk>=4 && vk<=6) || vk==8 || vk==9 ||
               vk==16 || vk==17 || vk==20 || (vk>=32 && vk<=40) || vk==45 ||
               (vk>=48 && vk<=57) || (vk>=65 && vk<=90) || (vk>=96 && vk<=111) ||
               (vk>=114 && vk<=123 && vk!=122) || (vk>=186 && vk<=192) ||
               (vk>=219 && vk<=222) || vk==226;
    }
    // Match the launcher's swaps. An empty optional slot must never
    // displace a primary key or make a held action require the wheel.
    enum class Result { changed, swapped, required, reserved, conflict };
    Result assign(Bind action,unsigned column,unsigned vk) {
        const unsigned row=unsigned(action);
        if (row>=keys.size() || column>=keys[row].size()) return Result::reserved;
        if (!vk && !column) return Result::required;
        if (vk && !valid(row,vk)) return Result::reserved;
        auto &current=keys[row][column];
        if (vk) for (unsigned i=0;i<count;++i) for (unsigned j=0;j<keys[i].size();++j) {
            if (keys[i][j]!=vk) continue;
            if (current ? !valid(i,current) : !j) return Result::conflict;
            std::swap(current,keys[i][j]);
            return i==row ? Result::changed : Result::swapped;
        }
        current=uint8_t(vk);
        return Result::changed;
    }
    static Bindings decode(const std::wstring &value) {
        Bindings map;
        if (value.size()!=3+count*6 || value.compare(0,3,L"PC1")) return {};
        auto digit=[](wchar_t ch) {
            if (ch>=L'0' && ch<=L'9') return ch-L'0';
            if (ch>=L'A' && ch<=L'F') return ch-L'A'+10;
            if (ch>=L'a' && ch<=L'f') return ch-L'a'+10;
            return -1;
        };
        bool used[256]{};
        unsigned pos=3;
        for (unsigned i=0; i<count; ++i) for (unsigned j=0; j<3; ++j) {
            int a=digit(value[pos++]), b=digit(value[pos++]);
            if (a<0 || b<0) return {};
            const unsigned vk=unsigned(16*a+b);
            if (!vk ? !j : (used[vk] || !valid(i,vk))) return {};
            used[vk]=true;
            map.keys[i][j]=uint8_t(vk);
        }
        return map;
    }
};

inline std::wstring keyName(unsigned vk) {
    if ((vk>='0' && vk<='9') || (vk>='A' && vk<='Z')) return std::wstring(1,wchar_t(vk));
    if (vk>=96 && vk<=105) return L"Num"+std::to_wstring(vk-96);
    if (vk>=112 && vk<=123) return L"F"+std::to_wstring(vk-111);
    switch(vk) {
        case 1:return L"LMB";case 2:return L"RMB";case 4:return L"MMB";
        case 5:return L"M4";case 6:return L"M5";case 8:return L"Bksp";
        case 9:return L"Tab";case 16:return L"Shift";case 17:return L"Ctrl";case 20:return L"Caps";
        case 32:return L"Space";case 33:return L"PgUp";case 34:return L"PgDn";
        case 35:return L"End";case 36:return L"Home";case 45:return L"Ins";
        case 37:return L"\u2190";case 38:return L"\u2191";case 39:return L"\u2192";case 40:return L"\u2193";
        case 106:return L"Num*";case 107:return L"Num+";case 108:return L"Num,";
        case 109:return L"Num-";case 110:return L"Num.";case 111:return L"Num/";
        case 186:return L";";case 187:return L"=";case 188:return L",";case 189:return L"-";
        case 190:return L".";case 191:return L"/";case 192:return L"\x60";case 219:return L"[";
        case 220:return L"\\";case 221:return L"]";case 222:return L"'";case 226:return L"OEM";
        case wheelUp:return L"WhUp";case wheelDown:return L"WhDn";
        default:return L"";
    }
}

// Accumulate short lateral swipes independent of the camera's frame rate.
// One gesture is one switch. Continued motion needs a rest before rearming.
struct MouseFlick {
    float x=0, y=0;
    uint64_t start=0, last=0, until=0;
    int direction=0;
    bool latched=false;
    int update(bool locked,float dx,float dy,uint64_t ms) {
        if (!locked) { *this={}; return 0; }
        if (ms-last>=105 && ms>=until) latched=false;
        if (dx || dy) {
            last=ms;
            if (!latched) {
                if (!start || ms-start>105 || x*dx<0) { x=y=0; start=ms; }
                x+=dx; y+=std::fabs(dy);
                if (std::fabs(x)>=.125f && std::fabs(x)>y*1.4f) {
                    direction=x>0 ? 1 : -1;
                    latched=true; until=ms+55; start=0; x=y=0;
                }
            }
        }
        return ms<until ? direction : 0;
    }
};
}

#pragma once

enum { REMAP_STICK_ICON, REMAP_LB_ICON, REMAP_RB_ICON, REMAP_LT_ICON, REMAP_RT_ICON,
       REMAP_START_ICON, REMAP_BACK_ICON, REMAP_RIGHT_ICON, REMAP_LEFT_ICON, REMAP_UP_ICON, REMAP_DOWN_ICON, REMAP_DPAD_ICON };
enum { REMAP_ICON_COLUMNS=8, REMAP_ICON_CELL=64, REMAP_ATLAS_SIDE=REMAP_ICON_COLUMNS*REMAP_ICON_CELL };

// Private glyphs used only when formatting input hints. The wider keys
// occupy adjacent atlas cells. Both passes must use the same advance.
enum { KEY_Z_ICON=16, KEY_X_ICON, KEY_C_ICON, KEY_V_ICON, KEY_UP_ICON,
       KEY_DOWN_ICON, KEY_LEFT_ICON, KEY_RIGHT_ICON,
       KEY_ENTER_ICON=24, KEY_ESC_ICON=26, KEY_BACKSPACE_ICON=28,
       KEY_Q_ICON=31, KEY_TARGET_ICON, KEY_SPELL_ICON, KEY_LOOK_ICON=34, KEY_E_ICON=37 };
static inline int keyboard_tile(unsigned ch) {
    if (ch>=1 && ch<=8) return KEY_Z_ICON+ch-1;
    if (ch==11) return KEY_Q_ICON;
    if (ch==12) return KEY_E_ICON;
    if (ch==14) return KEY_ENTER_ICON;
    if (ch==15) return KEY_ESC_ICON;
    if (ch==16) return KEY_BACKSPACE_ICON;
    if (ch>=24 && ch<=26) return KEY_TARGET_ICON+ch-24;
    return -1;
}
static inline int keyboard_cells(unsigned ch) {
    return (ch==16 || ch==26) ? 3 : (ch==14 || ch==15) ? 2 : 1;
}

static inline int remap_icon_tile(unsigned ch)
{
    if (keyboard_tile(ch)>=0) return keyboard_tile(ch);
    if (ch == '@') return REMAP_STICK_ICON;
    if (ch >= 0x11 && ch <= 0x16) return REMAP_LB_ICON + ch - 0x11;
    if (ch == 0x17) return REMAP_DPAD_ICON;
    if (ch >= 0x1c && ch <= 0x1f) return REMAP_RIGHT_ICON + ch - 0x1c;
    return -1;
}

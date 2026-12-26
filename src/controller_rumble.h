#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { ED_RUMBLE_FOCUS=1, ED_RUMBLE_MENU=2 };

// A routing change invalidates any pulse that belonged to the old pad.
void ed_rumble_select(int slot, int family, const wchar_t *path, unsigned outputBytes);
void ed_rumble_set(uint16_t left, uint16_t right);
void ed_rumble_block(unsigned reason, int blocked);
void ed_rumble_shutdown(void);

#ifdef __cplusplus
}
#endif

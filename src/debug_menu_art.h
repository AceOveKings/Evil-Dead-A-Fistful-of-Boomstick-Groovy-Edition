#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

enum class DebugArt { fog, logo, cursor, accept, cancel, wordmark, paper, stick, notebook, blood, boomstick, emptyDrop, fullDrop, faceX, faceY, typeface, spellPaper, spatter, count };
bool build_remap_icons(uint32_t *pixels, const uint8_t *stick, const uint8_t *palette, bool ps);
bool draw_magazine_piece(HDC dc,int x,int y,int w,int h,int u,int v,int sw,int sh);
bool draw_debug_art(DebugArt art, HDC dc, int x, int y, int width, int height, BYTE opacity = 255);
int draw_frontend_caption(HDC dc, const uint8_t *font, const char *text, int x, int baseline, float scale,
                          uint32_t tint=0xffffff);
std::vector<uint8_t> frontend_result_row(const uint8_t *font, const char *label, const char *value,
                                         int width, int height);

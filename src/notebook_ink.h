#pragma once

#include <cstdint>
#include <cstddef>

namespace notebook {
struct Paper {
    uint32_t *pixels;
    int width, height;
};

// Coordinates are pixels on the sheet. Writing uses the original journal baseline.
// Spells.fnt and Spellpic.fnt are the spell menu's own pen and diagrams.
bool incantation(Paper paper,const wchar_t *text,float centerX,float baseline,float width,float scale,uint32_t ink);
// Each native diagram uses one black drawing and several red annotations.
struct DiagramPart {
    uint8_t spell,padding;
    int16_t x,baseline;
    uint8_t picture,red;
};
static_assert(sizeof(DiagramPart)==8);
bool spellDiagram(Paper paper,const DiagramPart *parts,size_t count,unsigned spell,
                  float centerX,float centerY,float width,float height,uint32_t ink,uint32_t red);
void spellFrame(Paper paper,float left,float top,float right,float bottom,uint32_t ink);
bool sigil(Paper paper,wchar_t id,float centerX,float centerY,float width,float height,uint32_t ink);
bool hasLetter(wchar_t c);
float measure(const wchar_t *text, size_t length);
void write(Paper paper, const wchar_t *text, size_t length, float x, float baseline,
           float scale, uint32_t ink, float progress = 1.f);
// A margin drawing, fitted by width and centered vertically on a ruled line.
void boomstickDoodle(Paper paper,float x,float centerY,float width,uint32_t ink);
bool mark(Paper paper, unsigned variant, float left, float right, float middle,
          float scale, uint32_t ink, float progress = 1.f);
}

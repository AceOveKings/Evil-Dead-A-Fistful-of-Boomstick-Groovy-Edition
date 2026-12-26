#pragma once
#include <stdint.h>

bool loadAshleyVoice();
bool replaceAshleyBlock(unsigned slot, uint32_t binding, uint32_t address, uint8_t *block);

#ifndef ICONS_H
#define ICONS_H

#include <stdint.h>

#include "settings.h"   // MOD_COUNT

#define ICON_W 15       // all icons are ICON_W x 7 px, drawn on one LCD page

extern const uint8_t ICON_MODULATION[MOD_COUNT][ICON_W];

#endif

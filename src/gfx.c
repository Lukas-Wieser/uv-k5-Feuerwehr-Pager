// Minimal drawing helpers on top of the ST7565 page framebuffer.

#include <string.h>

#include "driver/st7565.h"
#include "font.h"
#include "gfx.h"

void GFX_Clear(void)
{
    memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
}

uint8_t GFX_Text(uint8_t x, uint8_t page, const char *s)
{
    if (page >= LCD_PAGES)
        return x;
    for (; *s; s++) {
        if (x + GFX_CHAR_W > LCD_WIDTH)
            break;
        const char c = *s;
        if (c > ' ' && c <= '~')
            memcpy(&gFrameBuffer[page][x], gFontSmall[c - '!'], GFX_CHAR_W);
        x += GFX_CHAR_W + 1;
    }
    return x;
}

uint8_t GFX_TextWidth(const char *s)
{
    return (uint8_t)(strlen(s) * (GFX_CHAR_W + 1));
}

void GFX_TextRight(uint8_t right_x, uint8_t page, const char *s)
{
    const uint8_t w = GFX_TextWidth(s);
    GFX_Text(w > right_x ? 0 : right_x - w, page, s);
}

uint8_t GFX_BigDigits(uint8_t x, uint8_t page, const char *s)
{
    if (page + 1 >= LCD_PAGES)
        return x;
    for (; *s; s++) {
        const char c = *s;
        if (c == '.') {
            if (x + 3 <= LCD_WIDTH)
                memset(&gFrameBuffer[page + 1][x], 0x60, 2);
            x += 4;
            continue;
        }
        if (x + GFX_BIG_W > LCD_WIDTH)
            break;
        int idx = -1;
        if (c >= '0' && c <= '9')
            idx = c - '0';
        else if (c == '-')
            idx = 10;
        if (idx >= 0) {
            memcpy(&gFrameBuffer[page][x],     &gFontBigDigits[idx][0],  GFX_BIG_W);
            memcpy(&gFrameBuffer[page + 1][x], &gFontBigDigits[idx][10], GFX_BIG_W);
        }
        x += GFX_BIG_W + 2;
    }
    return x;
}

void GFX_HLine(uint8_t x0, uint8_t x1, uint8_t y)
{
    if (y >= LCD_HEIGHT)
        return;
    for (uint8_t x = x0; x <= x1 && x < LCD_WIDTH; x++)
        gFrameBuffer[y / 8][x] |= 1u << (y % 8);
}

void GFX_InvertPage(uint8_t page, uint8_t x0, uint8_t x1)
{
    if (page >= LCD_PAGES)
        return;
    for (uint8_t x = x0; x <= x1 && x < LCD_WIDTH; x++)
        gFrameBuffer[page][x] ^= 0xFF;
}

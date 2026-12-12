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

uint8_t GFX_BigText(uint8_t x, uint8_t page, const char *s)
{
    if (page + 1 >= LCD_PAGES)
        return x;

    for (; *s; s++) {
        if (x + GFX_BIG_TEXT_CHAR_W - 2 > LCD_WIDTH)
            break;

        const char c = *s;
        if (c > ' ' && c <= '~') {
            const uint8_t *glyph = gFontSmall[c - '!'];
            for (uint8_t column = 0; column < GFX_CHAR_W; column++) {
                for (uint8_t row = 0; row < 8; row++) {
                    if (!(glyph[column] & (1u << row)))
                        continue;

                    for (uint8_t dx = 0; dx < 2; dx++) {
                        for (uint8_t dy = 0; dy < 2; dy++) {
                            const uint8_t pixel_y = page * 8 + row * 2 + dy;
                            gFrameBuffer[pixel_y / 8][x + column * 2 + dx]
                                |= 1u << (pixel_y % 8);
                        }
                    }
                }
            }
        }
        x += GFX_BIG_TEXT_CHAR_W;
    }
    return x;
}

uint8_t GFX_TextTall(uint8_t x, uint8_t page, const char *s)
{
    if (page + 1 >= LCD_PAGES)
        return x;

    for (; *s; s++) {
        if (x + GFX_CHAR_W > LCD_WIDTH)
            break;

        const char c = *s;
        if (c > ' ' && c <= '~') {
            const uint8_t *glyph = gFontSmall[c - '!'];
            for (uint8_t column = 0; column < GFX_CHAR_W; column++) {
                for (uint8_t row = 0; row < 8; row++) {
                    if (!(glyph[column] & (1u << row)))
                        continue;

                    for (uint8_t dy = 0; dy < 2; dy++) {
                        const uint8_t pixel_y = page * 8 + row * 2 + dy;
                        gFrameBuffer[pixel_y / 8][x + column] |= 1u << (pixel_y % 8);
                    }
                }
            }
        }
        x += GFX_CHAR_W + 1;
    }
    return x;
}

void GFX_TextRight(uint8_t right_x, uint8_t page, const char *s)
{
    const uint8_t w = GFX_TextWidth(s);
    GFX_Text(w > right_x ? 0 : right_x - w, page, s);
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

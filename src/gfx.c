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

uint8_t GFX_TextLargePx(uint8_t x, uint8_t y, const char *s)
{
    if (y + 18 > LCD_HEIGHT)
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
                    // rows 0..7 -> 0-1, 2-4, 5-6, 7-9, 10-11, 12-13, 14-15, 16-17: about 2.3 times as tall
                    static const uint8_t top_of[8]    = { 0, 2, 5, 7, 10, 12, 14, 16 };
                    static const uint8_t height_of[8] = { 2, 3, 2, 3, 2, 2, 2, 2 };
                    const uint8_t top = (uint8_t)(y + top_of[row]);
                    for (uint8_t dy = 0; dy < height_of[row]; dy++) {
                        const uint8_t pixel_y = (uint8_t)(top + dy);
                        gFrameBuffer[pixel_y / 8][x + column] |= 1u << (pixel_y % 8);
                    }
                }
            }
        }
        x += GFX_CHAR_W + 1;
    }
    return x;
}

uint8_t GFX_TextPx(uint8_t x, uint8_t y, const char *s)
{
    if (y + 8 > LCD_HEIGHT)
        return x;

    for (; *s; s++) {
        if (x + GFX_CHAR_W > LCD_WIDTH)
            break;

        const char c = *s;
        if (c > ' ' && c <= '~') {
            const uint8_t *glyph = gFontSmall[c - '!'];
            for (uint8_t column = 0; column < GFX_CHAR_W; column++) {
                for (uint8_t row = 0; row < 8; row++) {
                    if (glyph[column] & (1u << row)) {
                        const uint8_t pixel_y = (uint8_t)(y + row);
                        gFrameBuffer[pixel_y / 8][x + column] |= 1u << (pixel_y % 8);
                    }
                }
            }
        }
        x += GFX_CHAR_W + 1;
    }
    return x;
}

void GFX_InvertRows(uint8_t y0, uint8_t y1, uint8_t x0, uint8_t x1)
{
    for (uint8_t y = y0; y <= y1 && y < LCD_HEIGHT; y++)
        for (uint8_t x = x0; x <= x1 && x < LCD_WIDTH; x++)
            gFrameBuffer[y / 8][x] ^= 1u << (y % 8);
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

void GFX_Battery(uint8_t x, uint8_t page, uint8_t fill)
{
    if (page >= LCD_PAGES || x + 13 > LCD_WIDTH)
        return;
    if (fill > 10)
        fill = 10;
    // body: columns 0..11 (frame), terminal: columns 12..13 -> 2 px, rows 0..6 of the page
    for (uint8_t c = 0; c < 12; c++) {
        uint8_t bits = 0;
        if (c == 0 || c == 11)
            bits = 0x7F;          // left and right edge
        else
            bits = 0x41;          // top and bottom edge
        if (c >= 1 && c <= fill)
            bits = 0x7F;          // filled column
        gFrameBuffer[page][x + c] = bits;
    }
    gFrameBuffer[page][x + 12] = 0x1C;   // terminal
}

// Splash lettering: each glyph column 3x wide, each of the 8 rows 3x tall (3 pages),
// 21 px per character.
uint8_t GFX_HugeText(uint8_t x, uint8_t page, const char *s)
{
    for (; *s; s++) {
        const char c = *s;
        if (page + 2 < LCD_PAGES && c > ' ' && c <= '~' && x + 18 <= LCD_WIDTH) {
            const uint8_t *glyph = gFontSmall[c - '!'];
            for (uint8_t column = 0; column < GFX_CHAR_W; column++) {
                for (uint8_t row = 0; row < 8; row++) {
                    if (!(glyph[column] & (1u << row)))
                        continue;
                    for (uint8_t dx = 0; dx < 3; dx++) {
                        for (uint8_t dy = 0; dy < 3; dy++) {
                            const uint8_t y = page * 8 + row * 3 + dy;
                            gFrameBuffer[y / 8][x + column * 3 + dx] |= 1u << (y % 8);
                        }
                    }
                }
            }
        }
        x += 21;
    }
    return x;
}

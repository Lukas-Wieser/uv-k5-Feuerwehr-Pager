#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#define GFX_CHAR_W 6   // small font glyph width (plus 1 px spacing)
#define GFX_BIG_W  10  // big digit glyph width (plus 2 px spacing), 2 pages tall
#define GFX_BIG_TEXT_CHAR_W 14

void    GFX_Clear(void);
uint8_t GFX_Text(uint8_t x, uint8_t page, const char *s);        // returns next x
uint8_t GFX_TextWidth(const char *s);
void    GFX_TextRight(uint8_t right_x, uint8_t page, const char *s);
uint8_t GFX_BigText(uint8_t x, uint8_t page, const char *s);
uint8_t GFX_TextTall(uint8_t x, uint8_t page, const char *s);    // 2 pages tall, small width
uint8_t GFX_TextMid(uint8_t x, uint8_t y, const char *s);     // small font stretched to 12 px, y in pixels
uint8_t GFX_TextTallPx(uint8_t x, uint8_t y, const char *s);  // small font stretched 2x vertically (14 px), at a pixel row
uint8_t GFX_TextPx(uint8_t x, uint8_t y, const char *s);      // small font at a pixel row
void    GFX_InvertRows(uint8_t y0, uint8_t y1, uint8_t x0, uint8_t x1);   // y0..y1 inclusive
uint8_t GFX_BigDigits(uint8_t x, uint8_t page, const char *s);   // digits, '-', '.'
void    GFX_HLine(uint8_t x0, uint8_t x1, uint8_t y);
// Battery symbol, 13 px wide, 7 px tall, on one page; fill = 0..10 filled columns
void    GFX_Battery(uint8_t x, uint8_t page, uint8_t fill);
void    GFX_InvertPage(uint8_t page, uint8_t x0, uint8_t x1);

#endif

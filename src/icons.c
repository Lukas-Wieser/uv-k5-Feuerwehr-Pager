// Modulation icons for the status line: 15 x 7 px, one byte per column,
// bit 0 = top row (ST7565 page format). Generated from the drawings below.

#include "icons.h"

const uint8_t ICON_MODULATION[MOD_COUNT][ICON_W] = {
    // FM: frequency changes (wide, narrow, narrow, wide)
    //   ...#...#.#...#.
    //   ..#.#..#.#..##.
    //   ..#.#..#.#..#.#
    //   ..#.#.#.#.#.#.#
    //   .#...##.#.##...
    //   #.....#.#.#....
    //   #.....#.#.#....
    [MOD_FM] = {0x60, 0x10, 0x0E, 0x01, 0x0E, 0x10, 0x78, 0x07, 0x78, 0x07, 0x78, 0x10, 0x0E, 0x03, 0x0C},
    // AM: amplitude envelope
    //   ....#.......#..
    //   ..#.#.#...#.#.#
    //   #.#.#.#.#.#.#.#
    //   #.#.#.#.#.#.#.#
    //   #.#.#.#.#.#.#.#
    //   ..#.#.#...#.#.#
    //   ....#.......#..
    [MOD_AM] = {0x1C, 0x00, 0x3E, 0x00, 0x7F, 0x00, 0x3E, 0x00, 0x1C, 0x00, 0x3E, 0x00, 0x7F, 0x00, 0x3E},
    // USB: carrier and upper sideband
    //   ....#..........
    //   ....#.#........
    //   ....#.###......
    //   ....#.#..##....
    //   ....#.#....##..
    //   ....#.#......#.
    //   ###############
    [MOD_USB] = {0x40, 0x40, 0x40, 0x40, 0x7F, 0x40, 0x7E, 0x44, 0x44, 0x48, 0x48, 0x50, 0x50, 0x60, 0x40},
};

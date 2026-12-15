#ifndef APP_H
#define APP_H

void APP_Init(void);
void APP_Tick10ms(void);   // called from the main loop once per 10 ms tick
// Battery (volts or symbol with charging mark, as set in the menu) in the top row, ending
// at right_x. Used by the screens of other modules.
void APP_DrawBattery(unsigned char right_x);
void APP_Redraw(void);     // request a screen refresh (e.g. after external changes)

#endif

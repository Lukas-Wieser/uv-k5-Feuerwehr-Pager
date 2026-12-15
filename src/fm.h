// FM broadcast radio (BK1080). The pager keeps listening on its channel while the radio
// plays; an alarm ends the FM mode.

#ifndef FM_H
#define FM_H

#include <stdbool.h>

#include "input.h"

#define FM_STATION_COUNT 20

void FM_Init(void);               // load stations, put the chip to sleep
bool FM_IsActive(void);
void FM_Start(void);
void FM_Stop(void);
void FM_Tick10ms(void);           // seek, alarm handling, signal
bool FM_HandleKey(KeyEvent_t ev); // true if the key was handled
void FM_ClearArmed(void);         // forget half-finished short-press detection
void FM_Draw(void);

#endif

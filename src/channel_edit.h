// Channel editor of the settings menu: create, edit and delete memories (CHIRP layout)

#ifndef CHANNEL_EDIT_H
#define CHANNEL_EDIT_H

#include <stdbool.h>

void CHEDIT_Open(bool secondary);   // false: selected channel, true: dual watch channel (with an "off" entry)
bool CHEDIT_IsActive(void);
bool CHEDIT_AcceptsRepeat(void);
// Keys as in the pager menu: '0'-'9', '+' UP, '-' DOWN, '\r' MENU, '\x1B' EXIT, 'R' for * and F
bool CHEDIT_HandleKey(char key);
void CHEDIT_Draw(void);

#endif

#ifndef MENU_PAGER_H
#define MENU_PAGER_H

#include <stdbool.h>
#include <stdint.h>

// Admin menu for pager mode configuration

typedef enum {
	MENU_PAGER_IDLE,
	MENU_PAGER_PIN_ENTRY,
	MENU_PAGER_MAIN,
	MENU_PAGER_MODE_SELECT,
	MENU_PAGER_SEQ_LIST,       // list of 5-tone sequences
	MENU_PAGER_SEQ_EDIT,       // fields of one sequence
	MENU_PAGER_SEQ_NAME,       // name entry (multi-tap)
	MENU_PAGER_SEQ_CODE,       // 5-digit code entry
	MENU_PAGER_SEQ_ALARM,      // alarm type with preview
	MENU_PAGER_SEQ_DURATION,   // maximum alarm duration
	MENU_PAGER_PIN_CONFIG,
	MENU_PAGER_ALARM_START,    // when loud alarms may start
	MENU_PAGER_CHANNEL_KEYS,   // UP/DOWN change the channel on the home screen
	MENU_PAGER_ZVEI_CHANNEL,   // channels that decode ZVEI with dual watch
	MENU_PAGER_DUAL_WATCH,     // second channel watched alternately
	MENU_PAGER_POWER_SAVE,     // receiver sleep between listening windows
	MENU_PAGER_TX_PIN,         // new transmit PIN
	MENU_PAGER_BACKLIGHT,      // display light on-time
	MENU_PAGER_MODE_SWITCH,    // allow switching the mode with *
	MENU_PAGER_BATTERY,        // battery as volts or symbol
	MENU_PAGER_VOLUME,         // volume of the pager channel and alarms
	MENU_PAGER_CHANNELS,       // channel editor (channel_edit.c)
} MenuPagerState_t;

// Initialize pager menu system
void MENU_PAGER_Init(void);

// Handle key press in menu
// Returns true if key was handled by menu
bool MENU_PAGER_HandleKey(char key);

// Draw menu on screen
void MENU_PAGER_Draw(void);

// Is menu active?
bool MENU_PAGER_IsActive(void);
bool MENU_PAGER_AcceptsRepeat(void);

// Exit menu
void MENU_PAGER_Exit(void);

#endif

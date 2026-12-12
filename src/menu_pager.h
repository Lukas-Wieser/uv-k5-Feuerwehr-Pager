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
	MENU_PAGER_CODE_CONFIG,
	MENU_PAGER_ALARM_CONFIG,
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

// Exit menu
void MENU_PAGER_Exit(void);

#endif

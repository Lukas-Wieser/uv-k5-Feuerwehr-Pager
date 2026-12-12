// Admin menu for pager mode configuration
//
// Provides a menu system for:
// - Entering admin PIN
// - Selecting pager mode (Standard/Listening/Disabled)
// - Configuring ZVEI codes
// - Selecting alarm types

#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#include "menu_pager.h"
#include "settings_pager.h"
#include "gfx.h"
#include "console.h"

typedef struct {
	MenuPagerState_t state;
	uint8_t pin_entry[4];
	uint8_t pin_index;
	bool pin_authenticated;
} MenuPagerContext_t;

static MenuPagerContext_t sMenuContext = {
	.state = MENU_PAGER_IDLE,
	.pin_authenticated = false,
};

void MENU_PAGER_Init(void)
{
	memset(&sMenuContext, 0, sizeof(sMenuContext));
	sMenuContext.state = MENU_PAGER_IDLE;
	sMenuContext.pin_authenticated = false;
}

bool MENU_PAGER_HandleKey(char key)
{
	// If PIN is not enabled, skip PIN entry
	if (!gSettingsPager.admin_pin.enabled) {
		sMenuContext.pin_authenticated = true;
		sMenuContext.state = MENU_PAGER_MAIN;
	}

	switch (sMenuContext.state) {
		case MENU_PAGER_IDLE:
			// Any key might trigger menu (depends on app state)
			return false;

		case MENU_PAGER_PIN_ENTRY:
			// Collect 4-digit PIN
			if (key >= '0' && key <= '9') {
				sMenuContext.pin_entry[sMenuContext.pin_index++] = key - '0';
				if (sMenuContext.pin_index >= 4) {
					// Validate PIN
					if (SETTINGS_PAGER_ValidatePIN(sMenuContext.pin_entry)) {
						sMenuContext.pin_authenticated = true;
						sMenuContext.state = MENU_PAGER_MAIN;
					} else {
						// Wrong PIN - reset
						sMenuContext.pin_index = 0;
						// Flash error message
					}
				}
				return true;
			} else if (key == '\x08' || key == '\x7F') {  // Backspace
				if (sMenuContext.pin_index > 0) {
					sMenuContext.pin_index--;
				}
				return true;
			} else if (key == '\x1B') {  // Escape
				sMenuContext.state = MENU_PAGER_IDLE;
				sMenuContext.pin_index = 0;
				return true;
			}
			break;

		case MENU_PAGER_MAIN:
			// Main menu navigation
			if (key == '1') {
				sMenuContext.state = MENU_PAGER_MODE_SELECT;
				return true;
			} else if (key == '2') {
				sMenuContext.state = MENU_PAGER_CODE_CONFIG;
				return true;
			} else if (key == '3') {
				sMenuContext.state = MENU_PAGER_ALARM_CONFIG;
				return true;
			} else if (key == '\x1B') {  // Escape - exit menu
				sMenuContext.state = MENU_PAGER_IDLE;
				sMenuContext.pin_authenticated = false;
				return true;
			}
			break;

		case MENU_PAGER_MODE_SELECT:
			// Mode selection (Disabled/Standard/Listening)
			if (key == '0') {
				gSettingsPager.mode = PAGER_MODE_DISABLED;
				SETTINGS_PAGER_Save();
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			} else if (key == '1') {
				gSettingsPager.mode = PAGER_MODE_STANDARD;
				SETTINGS_PAGER_Save();
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			} else if (key == '2') {
				gSettingsPager.mode = PAGER_MODE_LISTENING;
				SETTINGS_PAGER_Save();
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			break;

		case MENU_PAGER_CODE_CONFIG:
			// Code configuration (simplified)
			// Would need more complex UI for entering frequencies and codes
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			break;

		case MENU_PAGER_ALARM_CONFIG:
			// Alarm type selection
			if (key >= '0' && key <= '3') {
				uint8_t alarm_type __attribute__((unused)) = key - '0';
				// Would set alarm config here
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			break;

		default:
			break;
	}

	return false;
}

void MENU_PAGER_Draw(void)
{
	if (sMenuContext.state == MENU_PAGER_IDLE) {
		return;  // Don't draw anything
	}

	// Clear screen
	GFX_Clear();

	switch (sMenuContext.state) {
		case MENU_PAGER_PIN_ENTRY:
			GFX_Text(0, 0, "PAGER ADMIN");
			GFX_Text(0, 1, "Enter PIN:");
			// Draw PIN dots
			for (int i = 0; i < 4; i++) {
				GFX_Text(i * 2, 2, "*");
			}
			break;

		case MENU_PAGER_MAIN:
			GFX_Text(0, 0, "PAGER MENU");
			GFX_Text(0, 1, "1-Mode 2-Code");
			GFX_Text(0, 2, "3-Alarm ESC-Exit");
			break;

		case MENU_PAGER_MODE_SELECT:
			GFX_Text(0, 0, "PAGER MODE");
			GFX_Text(0, 1, "0-Disabled");
			GFX_Text(0, 2, "1-Standard");
			GFX_Text(0, 3, "2-Listening");
			break;

		case MENU_PAGER_CODE_CONFIG:
			GFX_Text(0, 0, "CODE CONFIG");
			GFX_Text(0, 1, "(TODO)");
			break;

		case MENU_PAGER_ALARM_CONFIG:
			GFX_Text(0, 0, "ALARM TYPE");
			GFX_Text(0, 1, "0-Tone440");
			GFX_Text(0, 2, "1-Tone880");
			GFX_Text(0, 3, "2-Siren");
			break;

		default:
			break;
	}
}

bool MENU_PAGER_IsActive(void)
{
	return sMenuContext.state != MENU_PAGER_IDLE;
}

void MENU_PAGER_Exit(void)
{
	sMenuContext.state = MENU_PAGER_IDLE;
	sMenuContext.pin_authenticated = false;
	sMenuContext.pin_index = 0;
}

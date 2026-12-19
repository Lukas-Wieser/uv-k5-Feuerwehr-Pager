// Admin menu for pager mode configuration
//
// Provides a menu system for:
// - Entering admin PIN
// - Selecting pager mode (Standard/Listening/Disabled)
// - Managing 5-tone sequences (name, code, alarm type with preview, duration, active)
// - Selecting the channel (with modulation and bandwidth)
// - Enabling/disabling the admin PIN

#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#include "menu_pager.h"
#include "alarm.h"
#include "audio.h"
#include "channel.h"
#include "channel_edit.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"
#include "gfx.h"
#include "console.h"
#include "driver/st7565.h"

#define ALARM_PREVIEW_MS      3000
#define LIST_ROWS             6
#define ADMIN_ITEM             11   // item id of the admin submenu
#define MODE_SWITCH_ITEM       12
#define DUAL_WATCH_ITEM        13
#define ZVEI_CHANNEL_ITEM      14
#define MAIN_ROWS             6   // pages 1-6, page 0 holds the title, page 7 the hint
#define EDIT_FIELD_COUNT      5
#define FIELD_NAME            0
#define FIELD_CODE            1
#define FIELD_ALARM           2
#define FIELD_DURATION        3
#define FIELD_ACTIVE          4

typedef struct {
	MenuPagerState_t state;
	uint8_t pin_entry[4];
	uint8_t pin_index;
	bool pin_error;
	bool pin_authenticated;
	bool pin_new;   // entering a new admin PIN

	uint8_t main_sel;   // selected item of the main menu
	uint8_t main_top;   // first visible item of the main menu

	uint8_t seq;        // selected sequence
	uint8_t list_top;   // first visible list row
	uint8_t field;      // selected field in the editor

	char code_text[PAGER_SEQUENCE_CODE_LENGTH + 1];
	uint8_t code_index;

	char name[PAGER_SEQUENCE_NAME_LENGTH + 1];   // space padded while editing
	uint8_t name_cursor;
	char tap_key;       // last digit key of the multi-tap input (0 = none)
	uint8_t tap_index;

} MenuPagerContext_t;

static MenuPagerContext_t sMenuContext = {
	.state = MENU_PAGER_IDLE,
	.pin_authenticated = false,
};

static void U32ToDec(uint32_t value, char *out, uint8_t width)
{
	for (int i = width - 1; i >= 0; i--) {
		out[i] = '0' + (value % 10);
		value /= 10;
	}
	out[width] = '\0';
}

static const char *AlarmLabel(uint8_t type)
{
	static const char *const labels[] = { "T440", "T880", "Woop", "Wail", "None" };
	return type < sizeof(labels) / sizeof(labels[0]) ? labels[type] : "Invalid";
}

#define ALARM_TYPE_MENU_COUNT 5   // ALARM_TYPE_TONE_440 .. ALARM_TYPE_NONE

static void SelectAlarmType(uint8_t type)
{
	SETTINGS_PAGER_SetAlarmType(sMenuContext.seq, (AlarmType_t)type);
	SETTINGS_PAGER_Save();
	ALARM_StopPreview();
	ALARM_Preview((AlarmType_t)type, ALARM_PREVIEW_MS);   // silent for ALARM_TYPE_NONE
}

// ---------------------------------------------------------------- name entry

// Multi-tap: pressing a digit repeatedly cycles through its characters;
// UP moves to the next position.
static const char *const sTapChars[10] = {
	" 0", "-.1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"
};

static void NameLoad(void)
{
	char name[PAGER_SEQUENCE_NAME_LENGTH + 1];
	SETTINGS_PAGER_GetName(sMenuContext.seq, name);

	memset(sMenuContext.name, ' ', PAGER_SEQUENCE_NAME_LENGTH);
	sMenuContext.name[PAGER_SEQUENCE_NAME_LENGTH] = '\0';
	memcpy(sMenuContext.name, name, strlen(name));
	sMenuContext.name_cursor = 0;
	sMenuContext.tap_key = 0;
	sMenuContext.tap_index = 0;
}

static void NameTap(char key)
{
	const char *chars = sTapChars[key - '0'];
	const uint8_t count = (uint8_t)strlen(chars);

	if (sMenuContext.tap_key == key) {
		sMenuContext.tap_index = (sMenuContext.tap_index + 1) % count;
	} else {
		sMenuContext.tap_key = key;
		sMenuContext.tap_index = 0;
	}
	sMenuContext.name[sMenuContext.name_cursor] = chars[sMenuContext.tap_index];
}

static bool NameTailBlank(uint8_t from)
{
	for (uint8_t i = from; i < PAGER_SEQUENCE_NAME_LENGTH; i++) {
		if (sMenuContext.name[i] != ' ') {
			return false;
		}
	}
	return true;
}

static void NameDelete(void)
{
	uint8_t position = sMenuContext.name_cursor;
	if (position > 0 && NameTailBlank(position)) {
		position--;   // cursor sits behind the text: delete the last character
		sMenuContext.name_cursor = position;
	}
	memmove(&sMenuContext.name[position], &sMenuContext.name[position + 1],
		PAGER_SEQUENCE_NAME_LENGTH - 1 - position);
	sMenuContext.name[PAGER_SEQUENCE_NAME_LENGTH - 1] = ' ';
	sMenuContext.tap_key = 0;
}

static void NameSave(void)
{
	char name[PAGER_SEQUENCE_NAME_LENGTH + 1];
	memcpy(name, sMenuContext.name, sizeof(name));
	uint8_t length = PAGER_SEQUENCE_NAME_LENGTH;
	while (length > 0 && name[length - 1] == ' ') {
		length--;
	}
	name[length] = '\0';
	SETTINGS_PAGER_SetName(sMenuContext.seq, name);
	SETTINGS_PAGER_Save();
}

// ---------------------------------------------------------------- handlers

static bool HandleSequenceList(char key)
{
	if (key == '\x1B') {
		sMenuContext.state = MENU_PAGER_MAIN;
		return true;
	}
	if (key == '-') {   // DOWN
		sMenuContext.seq = (sMenuContext.seq + 1) % PAGER_SEQUENCE_COUNT;
	} else if (key == '+') {   // UP
		sMenuContext.seq = (sMenuContext.seq + PAGER_SEQUENCE_COUNT - 1) % PAGER_SEQUENCE_COUNT;
	} else if (key == '\r') {
		sMenuContext.field = 0;
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	} else {
		return false;
	}

	if (sMenuContext.seq < sMenuContext.list_top) {
		sMenuContext.list_top = sMenuContext.seq;
	} else if (sMenuContext.seq >= sMenuContext.list_top + LIST_ROWS) {
		sMenuContext.list_top = sMenuContext.seq - (LIST_ROWS - 1);
	}
	return true;
}

static bool HandleSequenceEdit(char key)
{
	if (key == '\x1B') {
		sMenuContext.state = MENU_PAGER_SEQ_LIST;
		return true;
	}
	if (key == '-') {
		sMenuContext.field = (sMenuContext.field + 1) % EDIT_FIELD_COUNT;
		return true;
	}
	if (key == '+') {
		sMenuContext.field = (sMenuContext.field + EDIT_FIELD_COUNT - 1) % EDIT_FIELD_COUNT;
		return true;
	}
	if (key != '\r') {
		return false;
	}

	switch (sMenuContext.field) {
		case FIELD_NAME:
			NameLoad();
			sMenuContext.state = MENU_PAGER_SEQ_NAME;
			break;
		case FIELD_CODE:
			memset(sMenuContext.code_text, '_', PAGER_SEQUENCE_CODE_LENGTH);
			sMenuContext.code_text[PAGER_SEQUENCE_CODE_LENGTH] = '\0';
			sMenuContext.code_index = 0;
			sMenuContext.state = MENU_PAGER_SEQ_CODE;
			break;
		case FIELD_ALARM:
			sMenuContext.state = MENU_PAGER_SEQ_ALARM;
			break;
		case FIELD_DURATION:
			sMenuContext.state = MENU_PAGER_SEQ_DURATION;
			break;
		case FIELD_ACTIVE:
			// A sequence without a complete code cannot be activated
			if (SETTINGS_PAGER_IsActive(sMenuContext.seq)) {
				SETTINGS_PAGER_SetActive(sMenuContext.seq, false);
			} else if (SETTINGS_PAGER_HasCode(sMenuContext.seq)) {
				SETTINGS_PAGER_SetActive(sMenuContext.seq, true);
			}
			SETTINGS_PAGER_Save();
			break;
		default:
			break;
	}
	return true;
}

static bool HandleSequenceName(char key)
{
	if (key == '\x1B') {
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	}
	if (key == '\r') {
		NameSave();
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	}
	if (key >= '0' && key <= '9') {
		NameTap(key);
		return true;
	}
	if (key == '+') {   // UP: next position
		if (sMenuContext.name_cursor < PAGER_SEQUENCE_NAME_LENGTH - 1) {
			sMenuContext.name_cursor++;
		}
		sMenuContext.tap_key = 0;
		return true;
	}
	if (key == '-') {   // DOWN: previous position
		if (sMenuContext.name_cursor > 0) {
			sMenuContext.name_cursor--;
		}
		sMenuContext.tap_key = 0;
		return true;
	}
	if (key == 'R') {   // delete
		NameDelete();
		return true;
	}
	return false;
}

static bool HandleSequenceCode(char key)
{
	if (key == '\x1B') {
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	}
	if (key == '-') {   // DOWN: backspace
		if (sMenuContext.code_index > 0) {
			sMenuContext.code_text[--sMenuContext.code_index] = '_';
		}
		return true;
	}
	if ((key >= '0' && key <= '9') || key == 'R') {
		sMenuContext.code_text[sMenuContext.code_index++] = key;
		if (sMenuContext.code_index >= PAGER_SEQUENCE_CODE_LENGTH) {
			if (SETTINGS_PAGER_SetCodeText(sMenuContext.seq, sMenuContext.code_text)) {
				SETTINGS_PAGER_SetActive(sMenuContext.seq, true);
				SETTINGS_PAGER_Save();
			}
			sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		}
		return true;
	}
	return false;
}

static bool HandleSequenceAlarm(char key)
{
	const uint8_t current = SETTINGS_PAGER_GetAlarmType(sMenuContext.seq);

	if (key == '\x1B') {
		ALARM_StopPreview();
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	}
	if (key >= '0' && key < '0' + ALARM_TYPE_MENU_COUNT) {
		SelectAlarmType(key - '0');
		return true;
	}
	if (key == '-') {   // DOWN: next entry in the list
		SelectAlarmType((current + 1) % ALARM_TYPE_MENU_COUNT);
		return true;
	}
	if (key == '+') {   // UP: previous entry in the list
		SelectAlarmType((current + ALARM_TYPE_MENU_COUNT - 1) % ALARM_TYPE_MENU_COUNT);
		return true;
	}
	if (key == '\r') {   // replay
		ALARM_StopPreview();
		ALARM_Preview((AlarmType_t)current, ALARM_PREVIEW_MS);
		return true;
	}
	return false;
}

static bool HandleSequenceDuration(char key)
{
	const uint8_t current = SETTINGS_PAGER_GetDurationIndex(sMenuContext.seq);

	if (key == '\x1B' || key == '\r') {
		sMenuContext.state = MENU_PAGER_SEQ_EDIT;
		return true;
	}
	if (key == '+' && current + 1 < PAGER_DURATION_STEP_COUNT) {
		SETTINGS_PAGER_SetDurationIndex(sMenuContext.seq, current + 1);
		SETTINGS_PAGER_Save();
		return true;
	}
	if (key == '-' && current > 0) {
		SETTINGS_PAGER_SetDurationIndex(sMenuContext.seq, current - 1);
		SETTINGS_PAGER_Save();
		return true;
	}
	return key == '+' || key == '-';
}

// Next programmed channel (not the selected one) in the direction of the key, or off after
// the last one. Returns the new dual watch channel number, 0 = off.
static uint8_t NextDualWatch(uint8_t current, int direction)
{
	RadioChannel_t channel;
	uint8_t index;
	uint8_t start = current == 0
		? (direction > 0 ? CHANNEL_COUNT - 1 : 0) : (uint8_t)(current - 1);

	for (uint8_t tries = 0; tries < 2; tries++) {
		if (!CHANNEL_FindNext(start, direction, &index, &channel))
			return 0;
		const uint8_t number = (uint8_t)(index + 1);
		const bool wrapped = current != 0
			&& (direction > 0 ? number <= current : number >= current);
		if (wrapped)
			return 0;
		if (number != gSettings.channel_number)
			return number;
		start = index;   // skip the selected channel
		current = number;
	}
	return 0;
}

static bool sAdminMenu;   // the admin submenu is shown instead of the main menu

// Item ids (see OpenItem) shown in each menu
static const uint8_t sMainIds[]  = { 4, 8, 9, 10, ADMIN_ITEM };
static const uint8_t sAdminIds[] = { 0, 1, 2, 3, 5, MODE_SWITCH_ITEM, 6, 7, DUAL_WATCH_ITEM, ZVEI_CHANNEL_ITEM };

static uint8_t MenuCount(void)
{
	return sAdminMenu ? (uint8_t)sizeof(sAdminIds) : (uint8_t)sizeof(sMainIds);
}

static void ShowMenu(bool admin)
{
	sAdminMenu = admin;
	sMenuContext.main_sel = 0;
	sMenuContext.main_top = 0;
}

void MENU_PAGER_Init(void)
{
	memset(&sMenuContext, 0, sizeof(sMenuContext));
	sAdminMenu = false;

	// The main menu is always reachable; the admin submenu asks for the PIN when it is on.
	sMenuContext.pin_authenticated = !gSettingsPager.admin_pin.enabled;
	sMenuContext.state = MENU_PAGER_MAIN;
}

static uint8_t sPendingItem;

// Open an item of the main menu (0 .. MAIN_ITEM_COUNT-1)
static void OpenItem(uint8_t item)
{
	switch (item) {
	case 0:
		sMenuContext.state = MENU_PAGER_MODE_SELECT;
		break;
	case 1:
		sMenuContext.state = MENU_PAGER_SEQ_LIST;
		break;
	case 2:
		CHEDIT_Open();
		sMenuContext.state = MENU_PAGER_CHANNELS;
		break;
	case 3:
		sMenuContext.pin_new = false;
		sMenuContext.pin_index = 0;
		sMenuContext.state = MENU_PAGER_PIN_CONFIG;
		break;
	case 4:
		sMenuContext.state = MENU_PAGER_ALARM_START;
		break;
	case 5:
		sMenuContext.state = MENU_PAGER_CHANNEL_KEYS;
		break;
	case 6:
		sMenuContext.state = MENU_PAGER_POWER_SAVE;
		break;
	case 7:
		sMenuContext.pin_index = 0;
		sMenuContext.state = MENU_PAGER_TX_PIN;
		break;
	case 8:
		sMenuContext.state = MENU_PAGER_BACKLIGHT;
		break;
	case 9:
		sMenuContext.state = MENU_PAGER_BATTERY;
		break;
	case 10:
		sMenuContext.state = MENU_PAGER_VOLUME;
		break;
	case ZVEI_CHANNEL_ITEM:
		sMenuContext.state = MENU_PAGER_ZVEI_CHANNEL;
		break;
	case DUAL_WATCH_ITEM:
		sMenuContext.state = MENU_PAGER_DUAL_WATCH;
		break;
	case MODE_SWITCH_ITEM:
		sMenuContext.state = MENU_PAGER_MODE_SWITCH;
		break;
	case ADMIN_ITEM:
		ShowMenu(true);
		break;
	default:
		break;
	}
}

static void OpenMainItem(uint8_t sel)
{
	const uint8_t item = sAdminMenu ? sAdminIds[sel] : sMainIds[sel];
	if (item == ADMIN_ITEM && !sMenuContext.pin_authenticated) {
		sPendingItem = item;
		sMenuContext.pin_index = 0;
		sMenuContext.pin_error = false;
		sMenuContext.state = MENU_PAGER_PIN_ENTRY;
		return;
	}
	OpenItem(item);
}

bool MENU_PAGER_HandleKey(char key)
{
	switch (sMenuContext.state) {
		case MENU_PAGER_IDLE:
			// Any key might trigger menu (depends on app state)
			return false;

		case MENU_PAGER_PIN_ENTRY:
			// Collect 4-digit PIN
			if (key >= '0' && key <= '9') {
				sMenuContext.pin_error = false;
				sMenuContext.pin_entry[sMenuContext.pin_index++] = key - '0';
				if (sMenuContext.pin_index >= 4) {
					// Validate PIN
					if (SETTINGS_PAGER_ValidatePIN(sMenuContext.pin_entry)) {
						sMenuContext.pin_authenticated = true;
						sMenuContext.pin_index = 0;
						sMenuContext.state = MENU_PAGER_MAIN;
						OpenItem(sPendingItem);
					} else {
						// Wrong PIN - reset
						sMenuContext.pin_index = 0;
						sMenuContext.pin_error = true;
					}
				}
				return true;
			} else if (key == '\x08' || key == '\x7F') {  // Backspace
				if (sMenuContext.pin_index > 0) {
					sMenuContext.pin_index--;
				}
				return true;
			} else if (key == '\x1B') {  // Escape: back to the menu
				sMenuContext.state = MENU_PAGER_MAIN;
				sMenuContext.pin_index = 0;
				sMenuContext.pin_error = false;
				return true;
			}
			break;

		case MENU_PAGER_MAIN:
			if (key >= '1' && key <= '9') {   // item by number
				if ((uint8_t)(key - '1') < MenuCount()) {
					sMenuContext.main_sel = (uint8_t)(key - '1');
					OpenMainItem(sMenuContext.main_sel);
				}
				return true;
			} else if (key == '+') {                           // UP, wraps around
				sMenuContext.main_sel = sMenuContext.main_sel > 0
					? (uint8_t)(sMenuContext.main_sel - 1) : (uint8_t)(MenuCount() - 1);
				return true;
			} else if (key == '-') {                           // DOWN, wraps around
				sMenuContext.main_sel = sMenuContext.main_sel + 1 < MenuCount()
					? (uint8_t)(sMenuContext.main_sel + 1) : 0;
				return true;
			} else if (key == '\r') {                          // MENU opens the selection
				OpenMainItem(sMenuContext.main_sel);
				return true;
			} else if (key == '\x1B') {
				if (sAdminMenu) {   // back to the main menu, on "Admin settings"
					ShowMenu(false);
					sMenuContext.main_sel = (uint8_t)(sizeof(sMainIds) - 1);
				} else {            // leave the menu
					sMenuContext.state = MENU_PAGER_IDLE;
					sMenuContext.pin_authenticated = false;
				}
				return true;
			}
			break;

		case MENU_PAGER_MODE_SELECT:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '0') {
				gSettingsPager.mode = PAGER_MODE_DISABLED;
				SETTINGS_PAGER_Save();
				return true;
			} else if (key == '1') {
				gSettingsPager.mode = PAGER_MODE_STANDARD;
				SETTINGS_PAGER_Save();
				return true;
			} else if (key == '2') {
				gSettingsPager.mode = PAGER_MODE_LISTENING;
				SETTINGS_PAGER_Save();
				return true;
			} else if (key == '+' || key == '-') {   // UP: previous mode, DOWN: next mode
				const uint8_t count = PAGER_MODE_LISTENING + 1;
				gSettingsPager.mode = (uint8_t)((gSettingsPager.mode + (key == '-' ? 1 : count - 1)) % count);
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_ALARM_START:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0' || key == '1') {
				if (key == '+' || key == '-') {
					gSettingsPager.alarm_start = gSettingsPager.alarm_start == ALARM_START_SQUELCH
						? ALARM_START_TIMER : ALARM_START_SQUELCH;
				} else {
					gSettingsPager.alarm_start = key == '1' ? ALARM_START_SQUELCH : ALARM_START_TIMER;
				}
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_CHANNEL_KEYS:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0' || key == '1') {
				// channel_switch 1 = channel changes allowed; the menu shows the opposite
				if (key == '+' || key == '-') {
					gSettingsPager.channel_switch = gSettingsPager.channel_switch ? 0 : 1;
				} else {
					gSettingsPager.channel_switch = key == '1' ? 0 : 1;   // 1 = restrict ON
				}
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_TX_PIN:
			if (key == '\x1B') {
				sMenuContext.pin_index = 0;
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key >= '0' && key <= '9') {
				sMenuContext.pin_entry[sMenuContext.pin_index++] = (uint8_t)(key - '0');
				if (sMenuContext.pin_index >= 4) {
					SETTINGS_SetTxPin(sMenuContext.pin_entry);
					sMenuContext.pin_index = 0;
					sMenuContext.state = MENU_PAGER_MAIN;
				}
				return true;
			}
			if ((key == '-') && sMenuContext.pin_index > 0) {   // DOWN = backspace
				sMenuContext.pin_index--;
				return true;
			}
			break;

		case MENU_PAGER_POWER_SAVE:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0' || key == '1') {
				if (key == '+' || key == '-') {
					SETTINGS_PAGER_SetPowerSave(!SETTINGS_PAGER_GetPowerSave());
				} else {
					SETTINGS_PAGER_SetPowerSave(key == '1');
				}
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_ZVEI_CHANNEL:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || (key >= '0' && key <= '2')) {
				const uint8_t current = SETTINGS_PAGER_GetZveiChannel();
				SETTINGS_PAGER_SetZveiChannel(key >= '0' ? (uint8_t)(key - '0')
					: key == '+' ? (uint8_t)((current + 1) % 3) : (uint8_t)((current + 2) % 3));
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_DUAL_WATCH:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0') {
				SETTINGS_SetDualWatch(key == '0' ? 0
					: NextDualWatch(SETTINGS_GetDualWatch(), key == '+' ? 1 : -1));
				RADIO_Apply();
				return true;
			}
			break;

		case MENU_PAGER_BACKLIGHT:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-') {
				const uint8_t current = SETTINGS_PAGER_GetBacklightTime();
				SETTINGS_PAGER_SetBacklightTime(key == '+'
					? (uint8_t)((current + 1) % BACKLIGHT_TIME_COUNT)
					: (uint8_t)((current + BACKLIGHT_TIME_COUNT - 1) % BACKLIGHT_TIME_COUNT));
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_CHANNELS:
			if (!CHEDIT_HandleKey(key))
				return false;
			if (!CHEDIT_IsActive())
				sMenuContext.state = MENU_PAGER_MAIN;
			return true;

		case MENU_PAGER_VOLUME:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-') {
				const uint8_t current = SETTINGS_PAGER_GetVolumeCut();
				// UP = louder (less cut), DOWN = quieter
				const uint8_t next = key == '+'
					? (uint8_t)(current > 0 ? current - 1 : 0)
					: (uint8_t)(current + 1 < PAGER_VOLUME_LEVELS ? current + 1 : current);
				SETTINGS_PAGER_SetVolumeCut(next);
				SETTINGS_PAGER_Save();
				RADIO_ApplyVolume();
				AUDIO_PlayTone(440, 400);   // sample of the new level
				return true;
			}
			break;

		case MENU_PAGER_MODE_SWITCH:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0' || key == '1') {
				if (key == '+' || key == '-')
					SETTINGS_PAGER_SetModeSwitching(!SETTINGS_PAGER_GetModeSwitching());
				else
					SETTINGS_PAGER_SetModeSwitching(key == '1');
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_BATTERY:
			if (key == '\x1B') {
				sMenuContext.state = MENU_PAGER_MAIN;
				return true;
			}
			if (key == '+' || key == '-' || key == '0' || key == '1') {
				if (key == '+' || key == '-')
					SETTINGS_PAGER_SetBatterySymbol(!SETTINGS_PAGER_GetBatterySymbol());
				else
					SETTINGS_PAGER_SetBatterySymbol(key == '1');
				SETTINGS_PAGER_Save();
				return true;
			}
			break;

		case MENU_PAGER_SEQ_LIST:
			return HandleSequenceList(key);

		case MENU_PAGER_SEQ_EDIT:
			return HandleSequenceEdit(key);

		case MENU_PAGER_SEQ_NAME:
			return HandleSequenceName(key);

		case MENU_PAGER_SEQ_CODE:
			return HandleSequenceCode(key);

		case MENU_PAGER_SEQ_ALARM:
			return HandleSequenceAlarm(key);

		case MENU_PAGER_SEQ_DURATION:
			return HandleSequenceDuration(key);

		case MENU_PAGER_PIN_CONFIG:
			if (key == '\x1B') {
				if (sMenuContext.pin_new) {
					sMenuContext.pin_new = false;
					sMenuContext.pin_index = 0;
				} else {
					sMenuContext.state = MENU_PAGER_MAIN;
				}
				return true;
			}
			if (sMenuContext.pin_new) {
				if (key >= '0' && key <= '9') {
					sMenuContext.pin_entry[sMenuContext.pin_index++] = key - '0';
					if (sMenuContext.pin_index >= 4) {
						SETTINGS_PAGER_SetPINEnabled(true, sMenuContext.pin_entry);
						sMenuContext.pin_new = false;
						sMenuContext.pin_index = 0;
					}
					return true;
				}
				break;
			}
			if (key == '1') {   // enable, or change the PIN when already enabled
				sMenuContext.pin_new = true;
				sMenuContext.pin_index = 0;
				return true;
			}
			if (key == '+' || key == '-') {   // UP/DOWN toggle: ON asks for a new PIN
				if (gSettingsPager.admin_pin.enabled) {
					SETTINGS_PAGER_SetPINEnabled(false, NULL);
				} else {
					sMenuContext.pin_new = true;
					sMenuContext.pin_index = 0;
				}
				return true;
			}
			if (key == '0') {
				SETTINGS_PAGER_SetPINEnabled(false, NULL);
				return true;
			}
			break;

		default:
			break;
	}

	return false;
}

// ---------------------------------------------------------------- drawing

static void DrawSequenceList(void)
{
	GFX_Text(0, 0, "SEQUENCES");

	for (uint8_t row = 0; row < LIST_ROWS; row++) {
		const uint8_t index = sMenuContext.list_top + row;
		if (index >= PAGER_SEQUENCE_COUNT) {
			break;
		}

		char line[20];
		char name[PAGER_SEQUENCE_NAME_LENGTH + 1];
		U32ToDec(index + 1, line, 2);
		line[2] = SETTINGS_PAGER_IsActive(index) ? '*' : ' ';
		SETTINGS_PAGER_GetCodeText(index, line + 3);
		line[8] = ' ';
		SETTINGS_PAGER_GetName(index, name);
		name[9] = '\0';
		strcpy(line + 9, name);

		GFX_Text(0, 1 + row, line);
		if (index == sMenuContext.seq) {
			GFX_InvertPage(1 + row, 0, LCD_WIDTH - 1);
		}
	}

	GFX_Text(0, 7, "MENU=Edit EXIT=Back");
}

static void DrawSequenceEdit(void)
{
	char title[16] = "SEQUENCE ";
	char value[PAGER_SEQUENCE_NAME_LENGTH + 1];
	const uint8_t seq = sMenuContext.seq;

	U32ToDec(seq + 1, title + 9, 2);
	GFX_Text(0, 0, title);

	GFX_Text(0, 1, "Name");
	SETTINGS_PAGER_GetName(seq, value);
	GFX_Text(49, 1, value);

	GFX_Text(0, 2, "Code");
	SETTINGS_PAGER_GetCodeText(seq, value);
	GFX_Text(49, 2, value);

	GFX_Text(0, 3, "Alarm");
	GFX_Text(49, 3, AlarmLabel(SETTINGS_PAGER_GetAlarmType(seq)));

	GFX_Text(0, 4, "Time");
	SETTINGS_PAGER_DurationText(SETTINGS_PAGER_GetDurationIndex(seq), value);
	GFX_Text(49, 4, value);

	GFX_Text(0, 5, "Active");
	GFX_Text(49, 5, SETTINGS_PAGER_IsActive(seq) ? "ON" : "OFF");

	GFX_InvertPage(1 + sMenuContext.field, 0, LCD_WIDTH - 1);
	GFX_Text(0, 7, "UP/DN MENU=Edit");
}

static void DrawSequenceName(void)
{
	GFX_Text(0, 0, "EDIT NAME");
	GFX_Text(0, 2, sMenuContext.name);
	const uint8_t x = sMenuContext.name_cursor * (GFX_CHAR_W + 1);
	GFX_InvertPage(2, x, x + GFX_CHAR_W);
	GFX_Text(0, 4, "2-9 letters 0=_ 1=-.");
	GFX_Text(0, 5, "UP/DN=cursor R=del");
	GFX_Text(0, 6, "MENU=Save EXIT=Back");
}

static void DrawSequenceAlarm(void)
{
	char title[16] = "ALARM  ";
	U32ToDec(sMenuContext.seq + 1, title + 6, 2);
	GFX_Text(0, 0, title);
	for (uint8_t type = 0; type < ALARM_TYPE_MENU_COUNT; type++) {
		char line[16] = "0 ";
		line[0] = '0' + type;
		strcpy(line + 2, AlarmLabel(type));
		GFX_Text(0, 1 + type, line);
		if (SETTINGS_PAGER_GetAlarmType(sMenuContext.seq) == type) {
			GFX_Text(112, 1 + type, "*");
		}
	}
	GFX_Text(0, 6, "UP/DN=Change+Play");
	GFX_Text(0, 7, "MENU=Play EXIT=Back");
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
			{
				char progress[5] = "____";
				for (uint8_t i = 0; i < sMenuContext.pin_index; i++) {
					progress[i] = '*';
				}
				GFX_Text(0, 2, progress);
			}
			GFX_Text(0, 3, sMenuContext.pin_error ? "Wrong PIN" : "0-9 to enter");
			break;

		case MENU_PAGER_MAIN: {
			static const char *const mainItems[] = {
				" 1-Alarm Delay", " 2-Display time", " 3-Battery display", " 4-Pager volume",
				" 5-Admin settings",
			};
			const char *adminItems[] = {
				" 1-Mode", " 2-Sequences", " 3-Channels",
				gSettingsPager.admin_pin.enabled ? " 4-PIN (ON)" : " 4-PIN (OFF)",
				" 5-Lock channel", " 6-Mode switching", " 7-RX power save", " 8-TX PIN",
				" 9-Dual watch", "10-ZVEI channel",
			};
			const char *const *items = sAdminMenu ? adminItems : mainItems;
			const uint8_t count = MenuCount();

			if (sMenuContext.main_sel < sMenuContext.main_top) {
				sMenuContext.main_top = sMenuContext.main_sel;
			} else if (sMenuContext.main_sel >= sMenuContext.main_top + MAIN_ROWS) {
				sMenuContext.main_top = (uint8_t)(sMenuContext.main_sel - MAIN_ROWS + 1);
			}

			GFX_Text(0, 0, sAdminMenu ? "ADMIN SETTINGS" : "SETTINGS");
			GFX_Text(0, 7, sAdminMenu ? "EXIT=Back" : "EXIT=Close");
			for (uint8_t row = 0; row < MAIN_ROWS; row++) {
				const uint8_t item = sMenuContext.main_top + row;
				if (item >= count) {
					break;
				}
				GFX_Text(0, 1 + row, items[item]);
				if (item == sMenuContext.main_sel) {
					GFX_InvertPage(1 + row, 0, LCD_WIDTH - 1);
				}
			}
			break;
		}

		case MENU_PAGER_MODE_SELECT:
			GFX_Text(0, 0, "PAGER MODE");
			GFX_Text(0, 1, "0 Radio-Mode");
			GFX_Text(0, 2, "1 Pager-Mode");
			GFX_Text(0, 3, "2 Pager+Radio");
			if (gSettingsPager.mode == PAGER_MODE_DISABLED) GFX_Text(112, 1, "*");
			if (gSettingsPager.mode == PAGER_MODE_STANDARD) GFX_Text(112, 2, "*");
			if (gSettingsPager.mode == PAGER_MODE_LISTENING) GFX_Text(112, 3, "*");
			GFX_Text(0, 5, "* = ACTIVE");
			GFX_Text(0, 6, "UP/DN=Change");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_ALARM_START:
			GFX_Text(0, 0, "ALARM DELAY");
			GFX_Text(0, 1, "Squelch closed");
			GFX_Text(0, 2, "After 7s quiet");
			GFX_Text(112, gSettingsPager.alarm_start == ALARM_START_SQUELCH ? 1 : 2, "*");
			GFX_Text(0, 4, "Squelch: nobody talks");
			GFX_Text(0, 5, "(max 60s, needs SQL)");
			GFX_Text(0, 6, "UP/DN=Change");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_CHANNEL_KEYS:
			GFX_Text(0, 0, "LOCK CHANNEL");
			GFX_Text(0, 1, "Off");
			GFX_Text(0, 2, "On");
			GFX_Text(112, gSettingsPager.channel_switch ? 1 : 2, "*");
			GFX_Text(0, 4, "On: channel is fixed,");
			GFX_Text(0, 5, "no UP/DN, no digits");
			GFX_Text(0, 6, "UP/DN=Change");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_TX_PIN: {
			char progress[5] = "____";
			for (uint8_t i = 0; i < sMenuContext.pin_index; i++) {
				progress[i] = '0' + sMenuContext.pin_entry[i];
			}
			GFX_Text(0, 0, "TX PIN");
			GFX_Text(0, 1, "New transmit PIN:");
			GFX_Text(0, 2, progress);
			GFX_Text(0, 4, "Default 0000");
			GFX_Text(0, 6, "DOWN=Back");
			GFX_Text(0, 7, "EXIT=Cancel");
			break;
		}

		case MENU_PAGER_POWER_SAVE:
			GFX_Text(0, 0, "RX POWER SAVE");
			GFX_Text(0, 1, "Off");
			GFX_Text(0, 2, "On (untested)");
			GFX_Text(112, SETTINGS_PAGER_GetPowerSave() ? 2 : 1, "*");
			GFX_Text(0, 3, "UP/DN=Change");
			GFX_Text(0, 4, "All modes");
			GFX_Text(0, 5, "Display dark only:");
			GFX_Text(0, 6, "radio naps, wakes");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_ZVEI_CHANNEL:
			GFX_Text(0, 0, "ZVEI CHANNEL");
			GFX_Text(0, 1, "0 Both channels");
			GFX_Text(0, 2, "1 Selected only");
			GFX_Text(0, 3, "2 Dual watch only");
			GFX_Text(112, (uint8_t)(1 + SETTINGS_PAGER_GetZveiChannel()), "*");
			GFX_Text(0, 5, "Where 5-tone codes");
			GFX_Text(0, 6, "count (dual watch)");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_DUAL_WATCH: {
			const uint8_t number = SETTINGS_GetDualWatch();
			RadioChannel_t channel;
			GFX_Text(0, 0, "DUAL WATCH");
			if (number != 0 && CHANNEL_Read((uint8_t)(number - 1), &channel)) {
				char line[24] = "CH ";
				char digits[4];
				digits[0] = (char)('0' + number / 100);
				digits[1] = (char)('0' + number / 10 % 10);
				digits[2] = (char)('0' + number % 10);
				digits[3] = '\0';
				strcat(line, digits[0] == '0' ? (digits[1] == '0' ? digits + 2 : digits + 1) : digits);
				GFX_Text(0, 2, line);
				GFX_Text(0, 3, channel.name);
			} else {
				GFX_Text(0, 2, "Off");
			}
			GFX_Text(0, 4, "UP/DN=Channel 0=Off");
			GFX_Text(0, 5, "Listens to this one");
			GFX_Text(0, 6, "alternately (untested)");
			GFX_Text(0, 7, "EXIT=Back");
			break;
		}

		case MENU_PAGER_BACKLIGHT: {
			static const char *const labels[BACKLIGHT_TIME_COUNT] = {
				"5 s", "10 s", "20 s", "30 s", "60 s", "Always on",
			};
			const uint8_t current = SETTINGS_PAGER_GetBacklightTime();
			GFX_Text(0, 0, "DISPLAY TIME");
			GFX_Text(0, 2, labels[current]);
			GFX_Text(0, 4, "UP/DN=Change");
			GFX_Text(0, 5, "after last key");
			GFX_Text(0, 7, "EXIT=Back");
			break;
		}

		case MENU_PAGER_CHANNELS:
			CHEDIT_Draw();
			break;

		case MENU_PAGER_VOLUME: {
			GFX_Text(0, 0, "PAGER VOLUME");
			// bar: level 0 = full
			const uint8_t steps = (uint8_t)(PAGER_VOLUME_LEVELS - SETTINGS_PAGER_GetVolumeCut());
			char bar[PAGER_VOLUME_LEVELS + 1];
			for (uint8_t i = 0; i < PAGER_VOLUME_LEVELS; i++)
				bar[i] = i < steps ? '#' : '.';
			bar[PAGER_VOLUME_LEVELS] = '\0';
			GFX_Text(0, 2, bar);
			GFX_Text(0, 4, "UP/DN=Change");
			GFX_Text(0, 5, "Pager channel and");
			GFX_Text(0, 6, "alarm tones only");
			GFX_Text(0, 7, "EXIT=Back");
			break;
		}

		case MENU_PAGER_MODE_SWITCH:
			GFX_Text(0, 0, "ALLOW MODE SWITCH");
			GFX_Text(0, 1, "Not allowed");
			GFX_Text(0, 2, "Allowed");
			GFX_Text(112, SETTINGS_PAGER_GetModeSwitching() ? 2 : 1, "*");
			GFX_Text(0, 4, "UP/DN=Change");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_BATTERY:
			GFX_Text(0, 0, "BATTERY DISPLAY");
			GFX_Text(0, 1, "Volt");
			GFX_Text(0, 2, "Symbol");
			GFX_Text(112, SETTINGS_PAGER_GetBatterySymbol() ? 2 : 1, "*");
			GFX_Text(0, 4, "UP/DN=Change");
			GFX_Text(0, 7, "EXIT=Back");
			break;

		case MENU_PAGER_SEQ_LIST:
			DrawSequenceList();
			break;

		case MENU_PAGER_SEQ_EDIT:
			DrawSequenceEdit();
			break;

		case MENU_PAGER_SEQ_NAME:
			DrawSequenceName();
			break;

		case MENU_PAGER_SEQ_CODE: {
			GFX_Text(0, 0, "ENTER CODE");
			GFX_Text(0, 2, sMenuContext.code_text);
			GFX_Text(0, 4, "0-9 / *=R");
			GFX_Text(0, 5, "DOWN=Delete");
			GFX_Text(0, 7, "EXIT=Cancel");
			break;
		}

		case MENU_PAGER_SEQ_ALARM:
			DrawSequenceAlarm();
			break;

		case MENU_PAGER_SEQ_DURATION: {
			char duration[5];
			GFX_Text(0, 0, "ALARM DURATION");
			SETTINGS_PAGER_DurationText(SETTINGS_PAGER_GetDurationIndex(sMenuContext.seq), duration);
			GFX_Text(0, 2, duration);
			GFX_Text(0, 4, "UP/DN=Change");
			GFX_Text(0, 5, "PTT stops alarm");
			GFX_Text(0, 7, "EXIT=Back");
			break;
		}

		case MENU_PAGER_PIN_CONFIG:
			GFX_Text(0, 0, "ADMIN PIN");
			if (sMenuContext.pin_new) {
				char progress[5] = "____";
				for (uint8_t i = 0; i < sMenuContext.pin_index; i++) {
					progress[i] = '0' + sMenuContext.pin_entry[i];
				}
				GFX_Text(0, 1, "New PIN:");
				GFX_Text(0, 2, progress);
				GFX_Text(0, 7, "EXIT=Cancel");
			} else {
				GFX_Text(0, 1, gSettingsPager.admin_pin.enabled ? "PIN: ON" : "PIN: OFF");
				GFX_Text(0, 3, "1 Enable/change");
				GFX_Text(0, 4, "0 Disable");
				if (!gSettingsPager.admin_pin.enabled) {
					GFX_Text(0, 5, "Menu open to all!");
				}
				GFX_Text(0, 6, "UP/DN=ON/OFF");
				GFX_Text(0, 7, "EXIT=Back");
			}
			break;

		default:
			break;
	}
}

bool MENU_PAGER_AcceptsRepeat(void)
{
	return sMenuContext.state == MENU_PAGER_CHANNELS && CHEDIT_AcceptsRepeat();
}

bool MENU_PAGER_IsActive(void)
{
	return sMenuContext.state != MENU_PAGER_IDLE;
}

void MENU_PAGER_Exit(void)
{
	ALARM_StopPreview();
	sMenuContext.state = MENU_PAGER_IDLE;
	sMenuContext.pin_authenticated = false;
	sMenuContext.pin_index = 0;
}

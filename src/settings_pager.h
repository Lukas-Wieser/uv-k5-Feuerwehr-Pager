#ifndef SETTINGS_PAGER_H
#define SETTINGS_PAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "alarm.h"
#include "zvei.h"

// Pager settings, stored in the EEPROM area after Settings_t (see settings.h):
// 0x1D10 - 0x1DFF, i.e. at most 240 bytes. Layout version 3.

#define SETTINGS_PAGER_EEPROM_ADDR 0x1D10
#define SETTINGS_PAGER_EEPROM_SIZE 240
#define SETTINGS_PAGER_MAGIC       0x5041474Eu
#define SETTINGS_PAGER_VERSION     3

#define PAGER_SEQUENCE_COUNT        16
#define PAGER_SEQUENCE_NAME_LENGTH  14
#define PAGER_SEQUENCE_CODE_LENGTH  5
#define PAGER_DURATION_STEP_COUNT   6

// Post-alarm RX: the channel audio opens with the first alarm and stays open this long
// after the last alarm ended
#define PAGER_POST_ALARM_RX_MS      300000u

typedef enum {
	PAGER_MODE_DISABLED = 0,
	PAGER_MODE_STANDARD,  // Wait for ZVEI, trigger alarm, then 5 min RX
	PAGER_MODE_LISTENING, // Always RX with audio on
} PagerMode_t;

// Admin PIN for protecting settings changes (4 digits)
typedef struct {
	uint8_t pin[4];  // digits 0-9
	bool    enabled; // is PIN protection active?
} AdminPIN_t;

// One 5-tone sequence with its alarm. 14 bytes = 112 bits, read as one little-endian bit stream.
//   code:  five nibbles (bits 0-19), 0-9 = digit, 10 = R (repeat), 0xF = not set
//   flags: bits 0-2 alarm type, bits 3-5 duration index, bit 7 active
//   name:  14 characters of 6 bits (ASCII 0x20-0x5F, upper case) = 84 bits. They fill the
//          unused nibble of code[2] (bits 20-23) followed by the 10 name bytes (bits 32-111).
typedef struct {
	uint8_t code[3];
	uint8_t flags;
	uint8_t name_bits[10];
} PagerSequence_t;

typedef struct {
	uint32_t        magic;
	uint8_t         version;
	uint8_t         mode;                 // PagerMode_t
	AdminPIN_t      admin_pin;
	bool            enable_post_alarm_rx;
	PagerSequence_t sequence[PAGER_SEQUENCE_COUNT];
	uint8_t         alarm_start;          // AlarmStart_t, appended last so the CHIRP layout stays valid
	uint8_t         channel_switch;       // 1 = channel changes allowed (UP/DOWN, number keys); 0 = channel restricted
	uint8_t         rx_power_save;        // bit 0: receiver sleeps between listening windows (radio.c); bits 1-2: ZVEI channel (0 both, 1 selected, 2 dual watch channel)
	uint8_t         display_flags;        // bits 0-2: display time (index + 1, 0 = default 10 s), bit 3: mode switching off, bit 4: battery as symbol, bits 5-7: volume cut; 0xFF (erased) = defaults
} SettingsPager_t;

// Display light on-time after a key press: 5, 10, 20, 30, 60 s or always on
#define BACKLIGHT_TIME_COUNT    6
#define BACKLIGHT_TIME_DEFAULT  1     // index of 10 s
#define BACKLIGHT_TIME_ALWAYS   5

// Index 0..BACKLIGHT_TIME_COUNT-1, the default for an unset or invalid value
uint8_t SETTINGS_PAGER_GetBacklightTime(void);
void    SETTINGS_PAGER_SetBacklightTime(uint8_t index);
// Seconds for an index, 0 for always on
uint16_t SETTINGS_PAGER_BacklightSeconds(uint8_t index);

// Volume of the pager channel and the alarm tones, relative to the FM radio: cut level 0 = full,
// higher levels attenuate more (see radio.c), default level 3 (bits 5-7 of display_flags)
#define PAGER_VOLUME_LEVELS 8
#define PAGER_VOLUME_DEFAULT_CUT 3   // 5 of 8 bars, -9 dB
uint8_t SETTINGS_PAGER_GetVolumeCut(void);
void    SETTINGS_PAGER_SetVolumeCut(uint8_t level);

// On which channels ZVEI tones are decoded when dual watch runs: 0 both, 1 the selected
// channel only, 2 the dual watch channel only
uint8_t SETTINGS_PAGER_GetZveiChannel(void);
void    SETTINGS_PAGER_SetZveiChannel(uint8_t value);
bool    SETTINGS_PAGER_GetPowerSave(void);
void    SETTINGS_PAGER_SetPowerSave(bool on);

// Battery in the status line: false = volts ("7.84V"), true = symbol
bool SETTINGS_PAGER_GetBatterySymbol(void);
void SETTINGS_PAGER_SetBatterySymbol(bool symbol);

// May the * key switch the mode? Default yes (bit 3 of display_flags, set = not allowed)
bool SETTINGS_PAGER_GetModeSwitching(void);
void SETTINGS_PAGER_SetModeSwitching(bool allowed);

_Static_assert(sizeof(PagerSequence_t) == 14, "PagerSequence_t must be 14 bytes");
_Static_assert(sizeof(SettingsPager_t) <= SETTINGS_PAGER_EEPROM_SIZE,
	"SettingsPager_t must fit into the EEPROM area");

extern SettingsPager_t gSettingsPager;

void SETTINGS_PAGER_Load(void);
void SETTINGS_PAGER_Save(void);
void SETTINGS_PAGER_ResetToDefaults(void);

// PIN validation (returns true if PIN is correct or disabled)
bool SETTINGS_PAGER_ValidatePIN(const uint8_t pin[4]);

// Enable/disable PIN protection
void SETTINGS_PAGER_SetPINEnabled(bool enabled, const uint8_t pin[4]);

// ---- sequence accessors (index 0 .. PAGER_SEQUENCE_COUNT-1) ----

// Code as characters '0'-'9', 'R'; unset positions are '_'. Terminated, 6 bytes.
void SETTINGS_PAGER_GetCodeText(uint8_t index, char out[PAGER_SEQUENCE_CODE_LENGTH + 1]);

// Set the code from five characters '0'-'9' or 'R'. Returns false for invalid input.
bool SETTINGS_PAGER_SetCodeText(uint8_t index, const char digits[PAGER_SEQUENCE_CODE_LENGTH]);

// True if all five positions of the code are set
bool SETTINGS_PAGER_HasCode(uint8_t index);

// Tone frequencies of the sequence code; false if the code is incomplete
bool SETTINGS_PAGER_GetCode(uint8_t index, ZVEI_Code_t *out);

// Name as terminated string (PAGER_SEQUENCE_NAME_LENGTH + 1 bytes)
void SETTINGS_PAGER_GetName(uint8_t index, char out[PAGER_SEQUENCE_NAME_LENGTH + 1]);
void SETTINGS_PAGER_SetName(uint8_t index, const char *name);   // terminated, truncated to 14 chars, stored upper case

bool        SETTINGS_PAGER_IsActive(uint8_t index);
void        SETTINGS_PAGER_SetActive(uint8_t index, bool active);
AlarmType_t SETTINGS_PAGER_GetAlarmType(uint8_t index);
void        SETTINGS_PAGER_SetAlarmType(uint8_t index, AlarmType_t type);
uint8_t     SETTINGS_PAGER_GetDurationIndex(uint8_t index);
void        SETTINGS_PAGER_SetDurationIndex(uint8_t index, uint8_t duration_index);
uint16_t    SETTINGS_PAGER_GetDurationMs(uint8_t index);

// Text such as "30s" for a duration index
void SETTINGS_PAGER_DurationText(uint8_t duration_index, char out[5]);

#endif

#ifndef SETTINGS_PAGER_H
#define SETTINGS_PAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "alarm.h"
#include "zvei.h"

// Extended settings for Pager mode
// Stored after the basic Settings_t structure in EEPROM

#define SETTINGS_PAGER_EEPROM_ADDR 0x0010
#define SETTINGS_PAGER_MAGIC       0x5041474Eu  // "PAGE"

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

// Alarm configuration preset
typedef struct {
	AlarmType_t type;
	uint16_t    duration_ms;
	uint32_t    post_alarm_rx_ms;
	bool        enabled;
} AlarmPreset_t;

// Pager settings structure (fits in 128 bytes for easy EEPROM alignment)
typedef struct {
	uint32_t    magic;              // SETTINGS_PAGER_MAGIC
	uint8_t     version;            // for future compatibility
	uint8_t     mode;               // PagerMode_t

	// ZVEI target codes (up to 2 different codes)
	ZVEI_Code_t target_code[2];
	bool        code_enabled[2];

	// Corresponding alarm configs
	AlarmPreset_t alarm_config[2];

	// Admin PIN
	AdminPIN_t  admin_pin;

	// Flags
	bool        enable_post_alarm_rx;  // 5 min RX window after alarm

	uint8_t     reserved[32];       // for future expansion
} SettingsPager_t;

_Static_assert(sizeof(SettingsPager_t) <= 256, "SettingsPager_t must fit in 256 bytes");

extern SettingsPager_t gSettingsPager;

void SETTINGS_PAGER_Load(void);
void SETTINGS_PAGER_Save(void);
void SETTINGS_PAGER_ResetToDefaults(void);

// PIN validation (returns true if PIN is correct or disabled)
bool SETTINGS_PAGER_ValidatePIN(const uint8_t pin[4]);

// Enable/disable PIN protection
void SETTINGS_PAGER_SetPINEnabled(bool enabled, const uint8_t pin[4]);

#endif

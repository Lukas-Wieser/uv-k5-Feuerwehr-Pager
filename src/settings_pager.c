// Pager-specific settings and configuration

#include <string.h>
#include <stdbool.h>

#include "settings_pager.h"
#include "driver/eeprom.h"

SettingsPager_t gSettingsPager = {
	.magic = SETTINGS_PAGER_MAGIC,
	.version = 1,
	.mode = PAGER_MODE_DISABLED,
	.admin_pin.enabled = false,
};

static void DefaultSettings(void)
{
	gSettingsPager.magic = SETTINGS_PAGER_MAGIC;
	gSettingsPager.version = 1;
	gSettingsPager.mode = PAGER_MODE_STANDARD;  // Standard mode (silent)

	// ZVEI Code 1: 1124, 1197, 1275, 1358, 1440 Hz
	gSettingsPager.target_code[0].tone1 = 1270;
	gSettingsPager.target_code[0].tone2 = 2400;
	gSettingsPager.target_code[0].tone3 = 1060;
	gSettingsPager.target_code[0].tone4 = 2400;
	gSettingsPager.target_code[0].tone5 = 2000;
	gSettingsPager.code_enabled[0] = true;  // Aktivieren

	// ZVEI Code 2: 1124, 1197, 1275, 1358, 1550 Hz (optional)
	gSettingsPager.target_code[1].tone1 = 1124;
	gSettingsPager.target_code[1].tone2 = 1197;
	gSettingsPager.target_code[1].tone3 = 1275;
	gSettingsPager.target_code[1].tone4 = 1358;
	gSettingsPager.target_code[1].tone5 = 1550;
	gSettingsPager.code_enabled[1] = true;  // Aktivieren

	// Alarm-Konfiguration
	gSettingsPager.alarm_config[0].type = 2;  // SIREN_WOOP
	gSettingsPager.alarm_config[0].duration_ms = 30000;  // 30 Sekunden
	gSettingsPager.alarm_config[0].post_alarm_rx_ms = 300000;  // 5 Minuten RX
	gSettingsPager.alarm_config[0].enabled = true;

	gSettingsPager.alarm_config[1].type = 3;  // SIREN_WAIL
	gSettingsPager.alarm_config[1].duration_ms = 30000;
	gSettingsPager.alarm_config[1].post_alarm_rx_ms = 300000;
	gSettingsPager.alarm_config[1].enabled = true;

	// Admin PIN (Standard: 1234)
	gSettingsPager.admin_pin.pin[0] = 1;
	gSettingsPager.admin_pin.pin[1] = 2;
	gSettingsPager.admin_pin.pin[2] = 3;
	gSettingsPager.admin_pin.pin[3] = 4;
	gSettingsPager.admin_pin.enabled = true;

	gSettingsPager.enable_post_alarm_rx = true;
}

void SETTINGS_PAGER_Load(void)
{
	SettingsPager_t temp;

	// Try to load from EEPROM
	EEPROM_ReadBuffer(SETTINGS_PAGER_EEPROM_ADDR, (uint8_t *)&temp, sizeof(temp));

	// Validate magic number
	if (temp.magic == SETTINGS_PAGER_MAGIC && temp.version == 1) {
		memcpy(&gSettingsPager, &temp, sizeof(temp));
	} else {
		// Invalid or corrupted, use defaults
		DefaultSettings();
		SETTINGS_PAGER_Save();
	}
}

void SETTINGS_PAGER_Save(void)
{
	gSettingsPager.magic = SETTINGS_PAGER_MAGIC;
	gSettingsPager.version = 1;

	// Write to EEPROM - API requires a buffer of fixed size
	// We need to write in 8-byte pages, so we'll split the write
	// into multiple pages
	uint8_t *pdata = (uint8_t *)&gSettingsPager;
	uint16_t remaining = sizeof(gSettingsPager);
	uint16_t addr = SETTINGS_PAGER_EEPROM_ADDR;

	// Write in 8-byte chunks
	while (remaining > 0) {
		uint16_t to_write = remaining > 8 ? 8 : remaining;
		EEPROM_WriteBuffer(addr, pdata);
		addr += 8;
		pdata += 8;
		remaining -= to_write;
	}
}

void SETTINGS_PAGER_ResetToDefaults(void)
{
	DefaultSettings();
	SETTINGS_PAGER_Save();
}

bool SETTINGS_PAGER_ValidatePIN(const uint8_t pin[4])
{
	// If PIN is disabled, always return true
	if (!gSettingsPager.admin_pin.enabled) {
		return true;
	}

	// Compare PIN digits
	for (int i = 0; i < 4; i++) {
		if (pin[i] != gSettingsPager.admin_pin.pin[i]) {
			return false;
		}
	}

	return true;
}

void SETTINGS_PAGER_SetPINEnabled(bool enabled, const uint8_t pin[4])
{
	gSettingsPager.admin_pin.enabled = enabled;

	if (enabled && pin) {
		memcpy(gSettingsPager.admin_pin.pin, pin, 4);
	} else {
		memset(gSettingsPager.admin_pin.pin, 0, 4);
	}

	SETTINGS_PAGER_Save();
}

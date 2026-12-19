// Pager-specific settings and configuration

#include <string.h>
#include <stdbool.h>

#include "settings_pager.h"
#include "driver/eeprom.h"

#define FLAG_TYPE_MASK      0x07
#define FLAG_DURATION_SHIFT 3
#define FLAG_DURATION_MASK  0x38
#define FLAG_ACTIVE         0x80
#define CODE_EMPTY          0x0F
#define DEFAULT_DURATION_INDEX 3   // 30 s

// Tone frequency of digit 0-9 and R, as stored by firmware with layout version 1
static const uint16_t sLegacyDigitHz[11] = {
	2400, 1060, 1160, 1270, 1400, 1530, 1670, 1830, 2000, 2200, 2600
};

static const uint16_t sDurationMs[PAGER_DURATION_STEP_COUNT] = {
	5000, 10000, 15000, 30000, 45000, 60000
};

// Layout version 1 (92 bytes): two fixed codes with their alarm presets.
// Only used to migrate settings of older firmware.
typedef struct {
	uint8_t  type;
	uint16_t duration_ms;
	uint32_t post_alarm_rx_ms;
	bool     enabled;
} LegacyPreset_t;

typedef struct {
	uint32_t       magic;
	uint8_t        version;
	uint8_t        mode;
	uint16_t       target_code[2][5];   // tone frequencies in Hz
	bool           code_enabled[2];
	LegacyPreset_t alarm_config[2];
	AdminPIN_t     admin_pin;
	bool           enable_post_alarm_rx;
	uint8_t        reserved[32];
} LegacySettingsV1_t;

_Static_assert(sizeof(LegacySettingsV1_t) == 92, "legacy v1 layout changed");

SettingsPager_t gSettingsPager = {
	.magic = SETTINGS_PAGER_MAGIC,
	.version = SETTINGS_PAGER_VERSION,
	.mode = PAGER_MODE_DISABLED,
	.admin_pin.enabled = false,
};

static uint8_t MakeFlags(AlarmType_t type, uint8_t duration_index, bool active)
{
	return (uint8_t)((type & FLAG_TYPE_MASK)
		| ((duration_index << FLAG_DURATION_SHIFT) & FLAG_DURATION_MASK)
		| (active ? FLAG_ACTIVE : 0));
}

static uint8_t GetNibble(const PagerSequence_t *sequence, uint8_t position)
{
	return (sequence->code[position / 2] >> ((position % 2) * 4)) & 0x0F;
}

static void SetNibble(PagerSequence_t *sequence, uint8_t position, uint8_t value)
{
	const uint8_t shift = (position % 2) * 4;
	sequence->code[position / 2] = (uint8_t)((sequence->code[position / 2] & ~(0x0F << shift))
		| ((value & 0x0F) << shift));
}

// Names use 6 bits per character (ASCII 0x20-0x5F). The 84 bits of the 14 characters are
// spread over the unused nibble of code[2] (stream bits 20-23) and the name bytes (bits 32-111).
static uint8_t NameBitPosition(uint8_t index)
{
	return index < 4 ? (uint8_t)(20 + index) : (uint8_t)(28 + index);
}

static char GetNameChar(const PagerSequence_t *sequence, uint8_t position)
{
	const uint8_t *raw = (const uint8_t *)sequence;
	uint8_t value = 0;
	for (uint8_t bit = 0; bit < 6; bit++) {
		const uint8_t pos = NameBitPosition((uint8_t)(position * 6 + bit));
		value |= (uint8_t)(((raw[pos / 8] >> (pos % 8)) & 1) << bit);
	}
	return (char)(' ' + value);
}

static void SetNameChar(PagerSequence_t *sequence, uint8_t position, char c)
{
	uint8_t *raw = (uint8_t *)sequence;
	if (c >= 'a' && c <= 'z') {
		c = (char)(c - 'a' + 'A');
	}
	const uint8_t value = (c >= ' ' && c <= '_') ? (uint8_t)(c - ' ') : 0;
	for (uint8_t bit = 0; bit < 6; bit++) {
		const uint8_t pos = NameBitPosition((uint8_t)(position * 6 + bit));
		raw[pos / 8] = (uint8_t)((raw[pos / 8] & ~(1 << (pos % 8))) | (((value >> bit) & 1) << (pos % 8)));
	}
}

static void SetNameOf(PagerSequence_t *sequence, const char *name)
{
	bool ended = false;
	for (uint8_t i = 0; i < PAGER_SEQUENCE_NAME_LENGTH; i++) {
		if (!ended && name[i] == '\0') {
			ended = true;
		}
		SetNameChar(sequence, i, ended ? ' ' : name[i]);
	}
}

static void ClearSequence(PagerSequence_t *sequence)
{
	memset(sequence, 0, sizeof(*sequence));
	memset(sequence->code, 0xFF, sizeof(sequence->code));
	sequence->code[2] = 0x0F;   // upper nibble belongs to the name bits
	sequence->flags = MakeFlags(ALARM_TYPE_SIREN_WOOP, DEFAULT_DURATION_INDEX, false);
}

static void DefaultSettings(void)
{
	memset(&gSettingsPager, 0, sizeof(gSettingsPager));
	gSettingsPager.magic = SETTINGS_PAGER_MAGIC;
	gSettingsPager.version = SETTINGS_PAGER_VERSION;
	gSettingsPager.mode = PAGER_MODE_STANDARD;  // Standard mode (silent)

	for (uint8_t i = 0; i < PAGER_SEQUENCE_COUNT; i++) {
		ClearSequence(&gSettingsPager.sequence[i]);
	}

	// Sequence 1: example code with the woop siren
	SETTINGS_PAGER_SetCodeText(0, "30108");
	SETTINGS_PAGER_SetName(0, "ALARM");
	SETTINGS_PAGER_SetAlarmType(0, ALARM_TYPE_SIREN_WOOP);
	SETTINGS_PAGER_SetActive(0, true);

	// Admin PIN (Standard: 1234)
	gSettingsPager.admin_pin.pin[0] = 1;
	gSettingsPager.admin_pin.pin[1] = 2;
	gSettingsPager.admin_pin.pin[2] = 3;
	gSettingsPager.admin_pin.pin[3] = 4;
	gSettingsPager.admin_pin.enabled = true;

	gSettingsPager.enable_post_alarm_rx = true;
	gSettingsPager.alarm_start = ALARM_START_SQUELCH;
}

static void MigrateFromV1(const LegacySettingsV1_t *old)
{
	DefaultSettings();
	for (uint8_t i = 0; i < PAGER_SEQUENCE_COUNT; i++) {
		ClearSequence(&gSettingsPager.sequence[i]);
	}

	gSettingsPager.mode = old->mode <= PAGER_MODE_LISTENING ? old->mode : PAGER_MODE_STANDARD;
	gSettingsPager.admin_pin = old->admin_pin;
	gSettingsPager.enable_post_alarm_rx = old->enable_post_alarm_rx;

	for (uint8_t slot = 0; slot < 2; slot++) {
		const uint16_t *tones = old->target_code[slot];
		PagerSequence_t *sequence = &gSettingsPager.sequence[slot];
		bool valid = true;

		for (uint8_t position = 0; position < PAGER_SEQUENCE_CODE_LENGTH; position++) {
			uint8_t digit = CODE_EMPTY;
			for (uint8_t d = 0; d <= 10; d++) {
				if (sLegacyDigitHz[d] == tones[position]) {
					digit = d;
					break;
				}
			}
			if (digit == CODE_EMPTY) {
				valid = false;
			}
			SetNibble(sequence, position, digit);
		}

		uint8_t duration_index = PAGER_DURATION_STEP_COUNT - 1;
		for (uint8_t i = 0; i < PAGER_DURATION_STEP_COUNT; i++) {
			if (sDurationMs[i] >= old->alarm_config[slot].duration_ms) {
				duration_index = i;
				break;
			}
		}
		if (old->alarm_config[slot].duration_ms == 0) {
			duration_index = DEFAULT_DURATION_INDEX;
		}

		const AlarmType_t type = old->alarm_config[slot].type < ALARM_TYPE_NONE
			? (AlarmType_t)old->alarm_config[slot].type : ALARM_TYPE_SIREN_WOOP;
		sequence->flags = MakeFlags(type, duration_index,
			valid && old->code_enabled[slot] && old->alarm_config[slot].enabled);
		SetNameOf(sequence, slot == 0 ? "CODE 1" : "CODE 2");
	}
}

void SETTINGS_PAGER_Load(void)
{
	uint8_t raw[SETTINGS_PAGER_EEPROM_SIZE];
	EEPROM_ReadBuffer(SETTINGS_PAGER_EEPROM_ADDR, raw, sizeof(raw));

	uint32_t magic;
	memcpy(&magic, raw, sizeof(magic));
	const uint8_t version = raw[4];

	if (magic == SETTINGS_PAGER_MAGIC && version == SETTINGS_PAGER_VERSION) {
		memcpy(&gSettingsPager, raw, sizeof(gSettingsPager));
		if (gSettingsPager.mode > PAGER_MODE_LISTENING) {
			gSettingsPager.mode = PAGER_MODE_STANDARD;
		}
		if (gSettingsPager.alarm_start > ALARM_START_SQUELCH) {
			gSettingsPager.alarm_start = ALARM_START_SQUELCH;   // 0xFF in an erased tail
		}
		if (gSettingsPager.channel_switch > 1) {
			gSettingsPager.channel_switch = 0;
		}
		if (gSettingsPager.rx_power_save > 0x07) {
			gSettingsPager.rx_power_save = 0;   // 0xFF in an erased tail
		}
	} else if (magic == SETTINGS_PAGER_MAGIC && version == 2) {
		// Same layout, but the names were plain ASCII in the 10 name bytes
		memcpy(&gSettingsPager, raw, sizeof(gSettingsPager));
		for (uint8_t i = 0; i < PAGER_SEQUENCE_COUNT; i++) {
			PagerSequence_t *sequence = &gSettingsPager.sequence[i];
			char name[11];
			memcpy(name, sequence->name_bits, 10);
			name[10] = '\0';
			for (uint8_t c = 0; c < 10; c++) {
				if ((uint8_t)name[c] < ' ' || (uint8_t)name[c] > '~') {
					name[c] = '\0';
					break;
				}
			}
			sequence->code[2] &= 0x0F;
			memset(sequence->name_bits, 0, sizeof(sequence->name_bits));
			SetNameOf(sequence, name);
		}
		if (gSettingsPager.mode > PAGER_MODE_LISTENING) {
			gSettingsPager.mode = PAGER_MODE_STANDARD;
		}
		if (gSettingsPager.alarm_start > ALARM_START_SQUELCH) {
			gSettingsPager.alarm_start = ALARM_START_SQUELCH;
		}
		gSettingsPager.channel_switch = 0;
		gSettingsPager.rx_power_save = 0;
		gSettingsPager.display_flags = 0;
		SETTINGS_PAGER_Save();
	} else if (magic == SETTINGS_PAGER_MAGIC && version == 1) {
		LegacySettingsV1_t old;
		memcpy(&old, raw, sizeof(old));
		MigrateFromV1(&old);
		SETTINGS_PAGER_Save();
	} else {
		// Invalid or corrupted, use defaults
		DefaultSettings();
		SETTINGS_PAGER_Save();
	}
}

void SETTINGS_PAGER_Save(void)
{
	gSettingsPager.magic = SETTINGS_PAGER_MAGIC;
	gSettingsPager.version = SETTINGS_PAGER_VERSION;

	// EEPROM_WriteBuffer always writes 8 bytes and the structure is not a multiple of 8:
	// start from the current EEPROM content so the tail bytes are written back unchanged.
	uint8_t raw[SETTINGS_PAGER_EEPROM_SIZE];
	EEPROM_ReadBuffer(SETTINGS_PAGER_EEPROM_ADDR, raw, sizeof(raw));
	memcpy(raw, &gSettingsPager, sizeof(gSettingsPager));

	for (uint16_t offset = 0; offset < sizeof(raw); offset += 8) {
		EEPROM_WriteBuffer(SETTINGS_PAGER_EEPROM_ADDR + offset, raw + offset);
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

// ---------------------------------------------------------------- sequences

void SETTINGS_PAGER_GetCodeText(uint8_t index, char out[PAGER_SEQUENCE_CODE_LENGTH + 1])
{
	for (uint8_t i = 0; i < PAGER_SEQUENCE_CODE_LENGTH; i++) {
		const uint8_t nibble = index < PAGER_SEQUENCE_COUNT
			? GetNibble(&gSettingsPager.sequence[index], i) : CODE_EMPTY;
		out[i] = nibble <= 9 ? (char)('0' + nibble) : (nibble == 10 ? 'R' : '_');
	}
	out[PAGER_SEQUENCE_CODE_LENGTH] = '\0';
}

bool SETTINGS_PAGER_SetCodeText(uint8_t index, const char digits[PAGER_SEQUENCE_CODE_LENGTH])
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return false;
	}

	uint8_t values[PAGER_SEQUENCE_CODE_LENGTH];
	for (uint8_t i = 0; i < PAGER_SEQUENCE_CODE_LENGTH; i++) {
		if (digits[i] >= '0' && digits[i] <= '9') {
			values[i] = (uint8_t)(digits[i] - '0');
		} else if (digits[i] == 'R' || digits[i] == 'r') {
			values[i] = 10;
		} else {
			return false;
		}
	}

	for (uint8_t i = 0; i < PAGER_SEQUENCE_CODE_LENGTH; i++) {
		SetNibble(&gSettingsPager.sequence[index], i, values[i]);
	}
	return true;
}

bool SETTINGS_PAGER_HasCode(uint8_t index)
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return false;
	}
	for (uint8_t i = 0; i < PAGER_SEQUENCE_CODE_LENGTH; i++) {
		if (GetNibble(&gSettingsPager.sequence[index], i) > 10) {
			return false;
		}
	}
	return true;
}

bool SETTINGS_PAGER_GetCode(uint8_t index, ZVEI_Code_t *out)
{
	if (!SETTINGS_PAGER_HasCode(index)) {
		return false;
	}

	const PagerSequence_t *sequence = &gSettingsPager.sequence[index];
	uint8_t values[PAGER_SEQUENCE_CODE_LENGTH];
	for (uint8_t i = 0; i < PAGER_SEQUENCE_CODE_LENGTH; i++) {
		values[i] = GetNibble(sequence, i);
	}
	ZVEI_CodeFromValues(values, out);
	return true;
}

void SETTINGS_PAGER_GetName(uint8_t index, char out[PAGER_SEQUENCE_NAME_LENGTH + 1])
{
	uint8_t length = 0;
	if (index < PAGER_SEQUENCE_COUNT) {
		for (uint8_t i = 0; i < PAGER_SEQUENCE_NAME_LENGTH; i++) {
			out[i] = GetNameChar(&gSettingsPager.sequence[index], i);
			if (out[i] != ' ') {
				length = (uint8_t)(i + 1);   // trailing spaces are not part of the name
			}
		}
	}
	out[length] = '\0';
}

void SETTINGS_PAGER_SetName(uint8_t index, const char *name)
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return;
	}
	SetNameOf(&gSettingsPager.sequence[index], name);
}

bool SETTINGS_PAGER_IsActive(uint8_t index)
{
	return index < PAGER_SEQUENCE_COUNT
		&& (gSettingsPager.sequence[index].flags & FLAG_ACTIVE);
}

void SETTINGS_PAGER_SetActive(uint8_t index, bool active)
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return;
	}
	uint8_t *flags = &gSettingsPager.sequence[index].flags;
	*flags = active ? (*flags | FLAG_ACTIVE) : (*flags & (uint8_t)~FLAG_ACTIVE);
}

AlarmType_t SETTINGS_PAGER_GetAlarmType(uint8_t index)
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return ALARM_TYPE_NONE;
	}
	const uint8_t type = gSettingsPager.sequence[index].flags & FLAG_TYPE_MASK;
	return type <= ALARM_TYPE_NONE ? (AlarmType_t)type : ALARM_TYPE_NONE;
}

void SETTINGS_PAGER_SetAlarmType(uint8_t index, AlarmType_t type)
{
	if (index >= PAGER_SEQUENCE_COUNT || type > ALARM_TYPE_NONE) {
		return;
	}
	uint8_t *flags = &gSettingsPager.sequence[index].flags;
	*flags = (uint8_t)((*flags & ~FLAG_TYPE_MASK) | type);
}

uint8_t SETTINGS_PAGER_GetDurationIndex(uint8_t index)
{
	if (index >= PAGER_SEQUENCE_COUNT) {
		return DEFAULT_DURATION_INDEX;
	}
	const uint8_t duration_index =
		(gSettingsPager.sequence[index].flags & FLAG_DURATION_MASK) >> FLAG_DURATION_SHIFT;
	return duration_index < PAGER_DURATION_STEP_COUNT ? duration_index : DEFAULT_DURATION_INDEX;
}

void SETTINGS_PAGER_SetDurationIndex(uint8_t index, uint8_t duration_index)
{
	if (index >= PAGER_SEQUENCE_COUNT || duration_index >= PAGER_DURATION_STEP_COUNT) {
		return;
	}
	uint8_t *flags = &gSettingsPager.sequence[index].flags;
	*flags = (uint8_t)((*flags & ~FLAG_DURATION_MASK) | (duration_index << FLAG_DURATION_SHIFT));
}

uint16_t SETTINGS_PAGER_GetDurationMs(uint8_t index)
{
	return sDurationMs[SETTINGS_PAGER_GetDurationIndex(index)];
}

void SETTINGS_PAGER_DurationText(uint8_t duration_index, char out[5])
{
	if (duration_index >= PAGER_DURATION_STEP_COUNT) {
		duration_index = DEFAULT_DURATION_INDEX;
	}
	const uint8_t seconds = (uint8_t)(sDurationMs[duration_index] / 1000);
	uint8_t n = 0;
	if (seconds >= 10) {
		out[n++] = (char)('0' + seconds / 10);
	}
	out[n++] = (char)('0' + seconds % 10);
	out[n++] = 's';
	out[n] = '\0';
}

#define DISPLAY_FLAG_TIME_MASK   0x07
#define DISPLAY_FLAG_NO_MODE_SW  0x08   // set = the * key does not switch the mode
#define DISPLAY_FLAG_SYMBOL      0x10
#define DISPLAY_FLAG_VOL_SHIFT   5
#define DISPLAY_FLAG_VOL_MASK    0xE0

static uint8_t DisplayFlags(void)
{
	// An erased tail (0xFF) means: defaults
	return gSettingsPager.display_flags == 0xFF ? 0 : gSettingsPager.display_flags;
}

uint8_t SETTINGS_PAGER_GetBacklightTime(void)
{
	const uint8_t v = DisplayFlags() & DISPLAY_FLAG_TIME_MASK;
	return (v >= 1 && v <= BACKLIGHT_TIME_COUNT) ? (uint8_t)(v - 1) : BACKLIGHT_TIME_DEFAULT;
}

void SETTINGS_PAGER_SetBacklightTime(uint8_t index)
{
	if (index >= BACKLIGHT_TIME_COUNT)
		index = BACKLIGHT_TIME_DEFAULT;
	gSettingsPager.display_flags =
		(uint8_t)((DisplayFlags() & ~DISPLAY_FLAG_TIME_MASK) | (index + 1));
}

bool SETTINGS_PAGER_GetBatterySymbol(void)
{
	return (DisplayFlags() & DISPLAY_FLAG_SYMBOL) != 0;
}

void SETTINGS_PAGER_SetBatterySymbol(bool symbol)
{
	gSettingsPager.display_flags =
		(uint8_t)((DisplayFlags() & ~DISPLAY_FLAG_SYMBOL) | (symbol ? DISPLAY_FLAG_SYMBOL : 0));
}

// Stored value 0 = default (cut level 3, "5/8"); 1..7 = cut levels 0, 1, 2, 4, 5, 6, 7
uint8_t SETTINGS_PAGER_GetVolumeCut(void)
{
	const uint8_t v = (uint8_t)((DisplayFlags() & DISPLAY_FLAG_VOL_MASK) >> DISPLAY_FLAG_VOL_SHIFT);
	if (v == 0)
		return PAGER_VOLUME_DEFAULT_CUT;
	return v - 1 < PAGER_VOLUME_DEFAULT_CUT ? (uint8_t)(v - 1) : v;
}

void SETTINGS_PAGER_SetVolumeCut(uint8_t level)
{
	if (level >= PAGER_VOLUME_LEVELS)
		level = PAGER_VOLUME_DEFAULT_CUT;
	uint8_t v;
	if (level == PAGER_VOLUME_DEFAULT_CUT)
		v = 0;
	else
		v = level < PAGER_VOLUME_DEFAULT_CUT ? (uint8_t)(level + 1) : level;
	gSettingsPager.display_flags =
		(uint8_t)((DisplayFlags() & ~DISPLAY_FLAG_VOL_MASK) | (v << DISPLAY_FLAG_VOL_SHIFT));
}

bool SETTINGS_PAGER_GetModeSwitching(void)
{
	return (DisplayFlags() & DISPLAY_FLAG_NO_MODE_SW) == 0;
}

void SETTINGS_PAGER_SetModeSwitching(bool allowed)
{
	gSettingsPager.display_flags = (uint8_t)((DisplayFlags() & ~DISPLAY_FLAG_NO_MODE_SW)
		| (allowed ? 0 : DISPLAY_FLAG_NO_MODE_SW));
}

uint16_t SETTINGS_PAGER_BacklightSeconds(uint8_t index)
{
	static const uint16_t seconds[BACKLIGHT_TIME_COUNT] = { 5, 10, 20, 30, 60, 0 };
	return index < BACKLIGHT_TIME_COUNT ? seconds[index] : 10;
}

bool SETTINGS_PAGER_GetPowerSave(void)
{
	return (gSettingsPager.rx_power_save & 0x01) != 0 && gSettingsPager.rx_power_save <= 0x07;
}

void SETTINGS_PAGER_SetPowerSave(bool on)
{
	gSettingsPager.rx_power_save = (uint8_t)((gSettingsPager.rx_power_save & 0x06) | (on ? 1 : 0));
}

uint8_t SETTINGS_PAGER_GetZveiChannel(void)
{
	const uint8_t value = (uint8_t)((gSettingsPager.rx_power_save >> 1) & 0x03);
	return value <= 2 ? value : 0;
}

void SETTINGS_PAGER_SetZveiChannel(uint8_t value)
{
	gSettingsPager.rx_power_save = (uint8_t)((gSettingsPager.rx_power_save & 0x01)
		| ((value <= 2 ? value : 0) << 1));
}

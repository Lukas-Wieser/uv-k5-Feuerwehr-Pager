#include <stdint.h>
#include <string.h>

#include "channel.h"
#include "channel_edit.h"
#include "driver/st7565.h"
#include "gfx.h"
#include "radio.h"
#include "settings.h"

typedef enum {
	CE_OFF = 0,
	CE_SLOT,      // choose the memory
	CE_FIELDS,    // fields of one memory
	CE_ENUM,      // choose a value with UP/DOWN
	CE_NUMBER,    // type a frequency
	CE_NAME,      // multi-tap name entry
	CE_DELETE,    // confirm the deletion
} State_t;

typedef enum {
	F_NAME, F_FREQ, F_MOD, F_BW, F_SHIFT, F_OFFSET, F_POWER, F_TONE, F_ZVEI, F_DELETE, F_COUNT
} Field_t;

#define FIELD_ROWS      6
#define NUMBER_MAX_LEN  9   // "123.45678"

static State_t      sState;
static bool         sSecondary;        // choosing the dual watch channel (extra entry "off")
static uint8_t      sIndex;            // memory 0..199
static ChannelRaw_t sRaw;
static bool         sDirty;
static uint8_t      sField;
static uint8_t      sFieldTop;
static uint8_t      sValue;            // value while choosing from a list
static char         sNumber[NUMBER_MAX_LEN + 1];
static uint8_t      sNumberLen;
static bool         sInvalid;
static char         sGoto[4];          // memory number typed in the memory chooser
static uint8_t      sGotoLen;
static char         sName[CHANNEL_NAME_LENGTH + 1];
static uint8_t      sCursor;
static char         sTapKey;
static uint8_t      sTapIndex;

static const char *const sTapChars[10] = {
	" 0", "-.1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"
};

// ------------------------------------------------------------ record access

static uint32_t GetU32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void SetU32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

#define FREQUENCY   GetU32(&sRaw.record[0])
#define OFFSET      GetU32(&sRaw.record[4])
#define FLAGS1      sRaw.record[11]
#define FLAGS2      sRaw.record[12]

// 0 simplex, 1 plus, 2 minus, 3 no transmission ("minus" with the offset of the frequency)
static uint8_t ShiftValue(void)
{
	const uint8_t shift = FLAGS1 & 3;
	if (shift == 2 && OFFSET >= FREQUENCY)
		return 3;
	return shift == 3 ? 0 : shift;
}

static void SetShift(uint8_t value)
{
	const bool was_off = ShiftValue() == 3;
	if (value == 3) {
		FLAGS1 = (uint8_t)((FLAGS1 & ~3u) | 2);
		SetU32(&sRaw.record[4], FREQUENCY);
	} else {
		FLAGS1 = (uint8_t)((FLAGS1 & ~3u) | value);
		if (was_off)
			SetU32(&sRaw.record[4], 0);
	}
}

static uint8_t ToneValue(void)   // 0 off, 1..50 CTCSS, 51 = DCS (read only)
{
	const uint8_t type = sRaw.record[10] >> 4;
	if (type == 1 && sRaw.record[9] < CHANNEL_CTCSS_COUNT)
		return (uint8_t)(sRaw.record[9] + 1);
	return type >= 2 ? CHANNEL_CTCSS_COUNT + 1 : 0;
}

static void SetTone(uint8_t value)
{
	if (value == 0) {
		sRaw.record[10] &= 0x0F;
	} else {
		sRaw.record[9] = (uint8_t)(value - 1);
		sRaw.record[10] = (uint8_t)((sRaw.record[10] & 0x0F) | 0x10);
	}
}

static void Commit(void)
{
	if (!sDirty)
		return;
	sDirty = false;
	CHANNEL_WriteRaw(sIndex, &sRaw);
	sRaw.used = true;

	// the channel in use: apply the new values
	RadioChannel_t channel;
	if (gSettings.channel_number == sIndex + 1u && CHANNEL_Read(sIndex, &channel)) {
		CHANNEL_ApplyToSettings(sIndex, &channel);
		SETTINGS_Save();
		RADIO_Apply();
	} else if (SETTINGS_GetDualWatch() == sIndex + 1u) {
		RADIO_Apply();   // reload the dual watch channel
	}
}

static void LoadSlot(uint8_t index)
{
	sIndex = index;
	CHANNEL_ReadRaw(index, &sRaw);
	sDirty = false;
}

// ------------------------------------------------------------ formatting

static uint8_t PutNumber(char *out, uint32_t value, uint8_t width)
{
	for (int i = width - 1; i >= 0; i--) {
		out[i] = (char)('0' + value % 10);
		value /= 10;
	}
	return width;
}

// 145.5 MHz as "145.500", 446.00625 MHz as "446.00625"
static void FormatFrequency(uint32_t f, char *out)
{
	const uint32_t mhz = f / 100000;
	uint8_t n = 0;
	if (mhz >= 100)
		n = PutNumber(out, mhz, 3);
	else if (mhz >= 10)
		n = PutNumber(out, mhz, 2);
	else
		n = PutNumber(out, mhz, 1);
	out[n++] = '.';
	char fraction[5];
	PutNumber(fraction, f % 100000, 5);
	uint8_t digits = 5;
	while (digits > 3 && fraction[digits - 1] == '0')
		digits--;
	memcpy(&out[n], fraction, digits);
	out[n + digits] = '\0';
}

static void FormatName(char *out)
{
	uint8_t n = 0;
	for (; n < CHANNEL_NAME_LENGTH && sRaw.name[n] != 0 && sRaw.name[n] != 0xFF; n++)
		out[n] = (char)sRaw.name[n];
	out[n] = '\0';
}

static const char *ShiftText(uint8_t value)
{
	static const char *const text[] = { "Simplex", "Plus", "Minus", "No TX" };
	return text[value & 3];
}

static const char *PowerText(uint8_t value)
{
	static const char *const text[] = { "Low", "Mid", "High" };
	return text[value > 2 ? 0 : value];
}

static void FormatTone(uint8_t value, char *out)
{
	if (value == 0) {
		strcpy(out, "Off");
	} else if (value > CHANNEL_CTCSS_COUNT) {
		strcpy(out, "DCS");
	} else {
		const uint16_t tenth = RADIO_CtcssTenthHz((uint8_t)(value - 1));
		uint8_t n = 0;
		n = PutNumber(out, tenth / 10, tenth >= 1000 ? 3 : 2);
		out[n++] = '.';
		out[n++] = (char)('0' + tenth % 10);
		strcpy(&out[n], " Hz");
	}
}

static const char *const sFieldLabel[F_COUNT] = {
	"Name", "Freq", "Mod", "Width", "TX", "Offset", "Power", "Tone", "ZVEI", "Delete"
};

static void FormatFieldValue(uint8_t field, char *out)
{
	out[0] = '\0';
	switch (field) {
	case F_NAME:   FormatName(out); break;
	case F_FREQ:   FormatFrequency(FREQUENCY, out); break;
	case F_MOD:    strcpy(out, (FLAGS1 & 0x10) ? "AM" : "FM"); break;
	case F_BW:     strcpy(out, (FLAGS2 & 0x02) ? "Narrow" : "Wide"); break;
	case F_SHIFT:  strcpy(out, ShiftText(ShiftValue())); break;
	case F_OFFSET: FormatFrequency(OFFSET > 13000000 ? 0 : OFFSET, out); break;
	case F_POWER:  strcpy(out, PowerText((FLAGS2 >> 2) & 3)); break;
	case F_TONE:   FormatTone(ToneValue(), out); break;
	case F_ZVEI:   strcpy(out, (sRaw.attributes & CHANNEL_ATTR_ZVEI_OFF) ? "Off" : "On"); break;
	default:       break;
	}
}

// ------------------------------------------------------------ entry

static void NumberOpen(uint8_t field)
{
	sNumberLen = 0;
	sNumber[0] = '\0';
	sInvalid = false;
	sValue = field;
	sState = CE_NUMBER;
}

static bool NumberApply(void)
{
	uint32_t integer = 0, fraction = 0;
	uint8_t i = 0, fraction_digits = 0;
	for (; i < sNumberLen && sNumber[i] != '.'; i++)
		integer = integer * 10 + (uint8_t)(sNumber[i] - '0');
	if (i < sNumberLen)
		i++;
	for (; i < sNumberLen && fraction_digits < 5; i++, fraction_digits++)
		fraction = fraction * 10 + (uint8_t)(sNumber[i] - '0');
	for (; fraction_digits < 5; fraction_digits++)
		fraction *= 10;
	const uint32_t value = integer * 100000 + fraction;

	if (sValue == F_FREQ) {
		if (!RADIO_IsValidFrequency(value))
			return false;
		const bool was_off = ShiftValue() == 3;
		SetU32(&sRaw.record[0], value);
		if (was_off)
			SetU32(&sRaw.record[4], value);   // stays "no transmission"
	} else {
		if (value > 13000000)
			return false;
		SetU32(&sRaw.record[4], value);
	}
	sDirty = true;
	return true;
}

static void NameOpen(void)
{
	memset(sName, ' ', CHANNEL_NAME_LENGTH);
	sName[CHANNEL_NAME_LENGTH] = '\0';
	for (uint8_t i = 0; i < CHANNEL_NAME_LENGTH && sRaw.name[i] != 0; i++)
		sName[i] = (sRaw.name[i] >= 0x20 && sRaw.name[i] <= 0x7E) ? (char)sRaw.name[i] : '?';
	sCursor = 0;
	sTapKey = 0;
	sState = CE_NAME;
}

static void NameTap(char key)
{
	const char *chars = sTapChars[key - '0'];
	const uint8_t count = (uint8_t)strlen(chars);
	if (sTapKey == key) {
		sTapIndex = (uint8_t)((sTapIndex + 1) % count);
	} else {
		sTapKey = key;
		sTapIndex = 0;
	}
	sName[sCursor] = chars[sTapIndex];
}

static void NameSave(void)
{
	uint8_t length = CHANNEL_NAME_LENGTH;
	while (length > 0 && sName[length - 1] == ' ')
		length--;
	memset(sRaw.name, 0, sizeof(sRaw.name));
	memcpy(sRaw.name, sName, length);
	sDirty = true;
}

// ------------------------------------------------------------ enum values

static uint8_t EnumCount(uint8_t field)
{
	switch (field) {
	case F_MOD:
	case F_BW:
	case F_ZVEI:  return 2;
	case F_SHIFT: return 4;
	case F_POWER: return 3;
	case F_TONE:  return CHANNEL_CTCSS_COUNT + 1;   // off + 50 tones
	default:      return 1;
	}
}

static uint8_t EnumCurrent(uint8_t field)
{
	switch (field) {
	case F_MOD:   return (FLAGS1 & 0x10) ? 1 : 0;
	case F_BW:    return (FLAGS2 & 0x02) ? 1 : 0;
	case F_ZVEI:  return (sRaw.attributes & CHANNEL_ATTR_ZVEI_OFF) ? 0 : 1;
	case F_SHIFT: return ShiftValue();
	case F_POWER: return (uint8_t)(((FLAGS2 >> 2) & 3) > 2 ? 0 : (FLAGS2 >> 2) & 3);
	case F_TONE:  { const uint8_t t = ToneValue(); return t > CHANNEL_CTCSS_COUNT ? 0 : t; }
	default:      return 0;
	}
}

static void EnumStore(uint8_t field, uint8_t value)
{
	switch (field) {
	case F_MOD:   FLAGS1 = (uint8_t)((FLAGS1 & ~0x10u) | (value ? 0x10 : 0)); break;
	case F_BW:    FLAGS2 = (uint8_t)((FLAGS2 & ~0x02u) | (value ? 0x02 : 0)); break;
	case F_SHIFT: SetShift(value); break;
	case F_POWER: FLAGS2 = (uint8_t)((FLAGS2 & ~0x0Cu) | (value << 2)); break;
	case F_TONE:  SetTone(value); break;
	case F_ZVEI:  sRaw.attributes = (uint8_t)((sRaw.attributes & ~CHANNEL_ATTR_ZVEI_OFF) | (value ? 0 : CHANNEL_ATTR_ZVEI_OFF)); break;
	default:      break;
	}
	sDirty = true;
}

// ------------------------------------------------------------ public

#define SLOT_OFF CHANNEL_COUNT   // index of the "dual watch off" entry

static uint8_t SlotCount(void)
{
	return (uint8_t)(sSecondary ? CHANNEL_COUNT + 1 : CHANNEL_COUNT);
}

static void LoadAny(uint8_t index)
{
	if (index == SLOT_OFF) {
		sIndex = index;
		memset(&sRaw, 0, sizeof(sRaw));
		sDirty = false;
	} else {
		LoadSlot(index);
	}
}

// secondary = false: the selected channel; true: the dual watch channel
void CHEDIT_Open(bool secondary)
{
	sGotoLen = 0;
	sSecondary = secondary;
	if (secondary) {
		const uint8_t number = SETTINGS_GetDualWatch();
		LoadAny(number > 0 ? (uint8_t)(number - 1) : SLOT_OFF);
	} else {
		LoadSlot(gSettings.channel_number > 0 ? (uint8_t)(gSettings.channel_number - 1) : 0);
	}
	sState = CE_SLOT;
}

bool CHEDIT_AcceptsRepeat(void)
{
	return sState == CE_SLOT;   // held UP/DOWN scrolls through the memories
}

bool CHEDIT_IsActive(void)
{
	return sState != CE_OFF;
}

static bool HandleSlot(char key)
{
	if (key == '\x1B') {
		if (sGotoLen > 0)
			sGotoLen = 0;
		else
			sState = CE_OFF;
		return true;
	}
	if (key == '+' || key == '-') {
		sGotoLen = 0;
		const uint8_t count = SlotCount();
		LoadAny(key == '-' ? (uint8_t)((sIndex + 1) % count)
		                   : (uint8_t)((sIndex + count - 1) % count));
		return true;
	}
	if (key >= '0' && key <= '9') {
		sGoto[sGotoLen++] = key;
		if (sGotoLen == 3)
			key = '\r';   // third digit: go there
		else
			return true;
	}
	if (key == 'R' && sSecondary) {   // * or #: use this memory (or "off") for dual watch
		if (sIndex == SLOT_OFF || (sRaw.used && sIndex + 1u != gSettings.channel_number)) {
			SETTINGS_SetDualWatch(sIndex == SLOT_OFF ? 0 : (uint8_t)(sIndex + 1));
			RADIO_Apply();
		}
		return true;
	}
	if (key == 'R') {   // * or #: use this memory as the active channel
		RadioChannel_t channel;
		if (sRaw.used && CHANNEL_Read(sIndex, &channel)) {
			CHANNEL_ApplyToSettings(sIndex, &channel);
			SETTINGS_Save();
			RADIO_Apply();
		}
		return true;
	}
	if (key == '\r') {
		if (sGotoLen > 0) {
			uint16_t number = 0;
			for (uint8_t i = 0; i < sGotoLen; i++)
				number = (uint16_t)(number * 10 + (uint8_t)(sGoto[i] - '0'));
			sGotoLen = 0;
			if (number >= 1 && number <= CHANNEL_COUNT)
				LoadSlot((uint8_t)(number - 1));
			return true;
		}
		if (sIndex == SLOT_OFF)
			return true;   // nothing to edit
		sField = 0;
		sFieldTop = 0;
		sState = CE_FIELDS;
		return true;
	}
	return false;
}

static bool HandleFields(char key)
{
	if (key == '\x1B') {
		Commit();
		sState = CE_SLOT;
		return true;
	}
	if (key == '-') {
		sField = (uint8_t)((sField + 1) % F_COUNT);
	} else if (key == '+') {
		sField = (uint8_t)((sField + F_COUNT - 1) % F_COUNT);
	} else if (key == '\r') {
		switch (sField) {
		case F_NAME:
			NameOpen();
			break;
		case F_FREQ:
		case F_OFFSET:
			NumberOpen(sField);
			break;
		case F_DELETE:
			sState = CE_DELETE;
			break;
		default:
			sValue = EnumCurrent(sField);
			sState = CE_ENUM;
			break;
		}
		return true;
	} else {
		return false;
	}
	if (sField < sFieldTop)
		sFieldTop = sField;
	else if (sField >= sFieldTop + FIELD_ROWS)
		sFieldTop = (uint8_t)(sField - FIELD_ROWS + 1);
	return true;
}

static bool HandleEnum(char key)
{
	const uint8_t count = EnumCount(sField);
	if (key == '+' || key == '-') {
		sValue = key == '-' ? (uint8_t)((sValue + 1) % count)
		                    : (uint8_t)((sValue + count - 1) % count);
		EnumStore(sField, sValue);
		return true;
	}
	if (key == '\r' || key == '\x1B') {
		sState = CE_FIELDS;
		return true;
	}
	return false;
}

static bool HandleNumber(char key)
{
	if (key == '\x1B') {
		sState = CE_FIELDS;
		return true;
	}
	if (key == '\r') {
		if (sNumberLen > 0 && !NumberApply()) {
			sInvalid = true;
			return true;
		}
		sState = CE_FIELDS;
		return true;
	}
	sInvalid = false;
	if (key == '-') {
		if (sNumberLen > 0)
			sNumber[--sNumberLen] = '\0';
		return true;
	}
	if (sNumberLen < NUMBER_MAX_LEN) {
		if (key >= '0' && key <= '9') {
			sNumber[sNumberLen++] = key;
		} else if (key == 'R' && !strchr(sNumber, '.') && sNumberLen > 0) {
			sNumber[sNumberLen++] = '.';
		}
		sNumber[sNumberLen] = '\0';
	}
	return true;
}

static bool HandleName(char key)
{
	if (key == '\x1B') {
		sState = CE_FIELDS;
		return true;
	}
	if (key == '\r') {
		NameSave();
		sState = CE_FIELDS;
		return true;
	}
	if (key >= '0' && key <= '9') {
		NameTap(key);
		return true;
	}
	if (key == '+' && sCursor < CHANNEL_NAME_LENGTH - 1) {
		sCursor++;
		sTapKey = 0;
		return true;
	}
	if (key == '-' && sCursor > 0) {
		sCursor--;
		sTapKey = 0;
		return true;
	}
	if (key == 'R') {   // delete at the cursor, or the last character behind the text
		uint8_t position = sCursor;
		bool tail_blank = true;
		for (uint8_t i = position; i < CHANNEL_NAME_LENGTH; i++)
			if (sName[i] != ' ')
				tail_blank = false;
		if (position > 0 && tail_blank) {
			position--;
			sCursor = position;
		}
		memmove(&sName[position], &sName[position + 1], CHANNEL_NAME_LENGTH - 1 - position);
		sName[CHANNEL_NAME_LENGTH - 1] = ' ';
		sTapKey = 0;
		return true;
	}
	return true;
}

static bool HandleDelete(char key)
{
	if (key == '\r') {
		CHANNEL_Erase(sIndex);
		if (SETTINGS_GetDualWatch() == sIndex + 1u) {
			SETTINGS_SetDualWatch(0);   // the dual watch channel is gone
			RADIO_Apply();
		}
		LoadSlot(sIndex);
		sState = CE_SLOT;
		return true;
	}
	if (key == '\x1B') {
		sState = CE_FIELDS;
		return true;
	}
	return false;
}

bool CHEDIT_HandleKey(char key)
{
	switch (sState) {
	case CE_SLOT:   return HandleSlot(key);
	case CE_FIELDS: return HandleFields(key);
	case CE_ENUM:   return HandleEnum(key);
	case CE_NUMBER: return HandleNumber(key);
	case CE_NAME:   return HandleName(key);
	case CE_DELETE: return HandleDelete(key);
	default:        return false;
	}
}

// ------------------------------------------------------------ drawing

static void DrawHeader(const char *title)
{
	char head[24];
	uint8_t n = 0;
	while (title[n] && n < 12) {
		head[n] = title[n];
		n++;
	}
	head[n++] = ' ';
	n = (uint8_t)(n + PutNumber(&head[n], sIndex + 1u, 3));
	head[n] = '\0';
	GFX_Text(0, 0, head);
}

static void DrawSlot(void)
{
	GFX_Text(0, 0, sSecondary ? "SECONDARY" : "PRIMARY");
	char text[24];
	if (sIndex == SLOT_OFF) {
		GFX_Text(0, 2, "OFF");
		GFX_Text(0, 3, "No dual watch");
		if (SETTINGS_GetDualWatch() == 0)
			GFX_Text(112, 2, "*");
		GFX_Text(0, 5, "UP/DN or number");
		GFX_Text(0, 6, "*=Use");
		GFX_Text(0, 7, "EXIT=Back");
		return;
	}
	PutNumber(text, sIndex + 1u, 3);
	text[3] = '\0';
	GFX_Text(0, 2, text);
	if (sRaw.used) {
		char name[CHANNEL_NAME_LENGTH + 1];
		FormatName(name);
		GFX_Text(28, 2, name[0] ? name : "(no name)");
		if ((sSecondary ? SETTINGS_GetDualWatch() : gSettings.channel_number) == sIndex + 1u)
			GFX_Text(112, 2, "*");
		FormatFrequency(FREQUENCY, text);
		strcat(text, (FLAGS1 & 0x10) ? " AM" : " FM");
		GFX_Text(0, 3, text);
	} else {
		GFX_Text(28, 2, "(free)");
	}
	if (sGotoLen > 0) {
		char go[12] = "Go to ";
		memcpy(&go[6], sGoto, sGotoLen);
		go[6 + sGotoLen] = '_';
		go[7 + sGotoLen] = '\0';
		GFX_Text(0, 5, go);
		GFX_Text(0, 7, "MENU=Go EXIT=Esc");
	} else {
		GFX_Text(0, 5, "UP/DN or number");
		GFX_Text(0, 6, "MENU=Edit *=Use");
		GFX_Text(0, 7, "EXIT=Back");
	}
}

static void DrawFields(void)
{
	DrawHeader("EDIT");
	if (!sRaw.used)
		GFX_TextRight(LCD_WIDTH, 0, "NEW");
	for (uint8_t row = 0; row < FIELD_ROWS; row++) {
		const uint8_t field = (uint8_t)(sFieldTop + row);
		if (field >= F_COUNT)
			break;
		char line[24];
		strcpy(line, sFieldLabel[field]);
		while (strlen(line) < 7)
			strcat(line, " ");
		FormatFieldValue(field, &line[strlen(line)]);
		GFX_Text(0, (uint8_t)(1 + row), line);
		if (field == sField)
			GFX_InvertPage((uint8_t)(1 + row), 0, LCD_WIDTH - 1);
	}
	GFX_Text(0, 7, "MENU=Edit EXIT=Esc");
}

void CHEDIT_Draw(void)
{
	switch (sState) {
	case CE_SLOT:
		DrawSlot();
		break;
	case CE_FIELDS:
		DrawFields();
		break;
	case CE_ENUM: {
		char text[16];
		DrawHeader(sFieldLabel[sField]);
		if (sField == F_TONE) {
			FormatTone(sValue, text);
		} else {
			FormatFieldValue(sField, text);
		}
		GFX_Text(0, 3, text);
		GFX_Text(0, 5, "UP/DN=Change");
		GFX_Text(0, 7, "MENU/EXIT=Back");
		break;
	}
	case CE_NUMBER: {
		DrawHeader(sFieldLabel[sField]);
		char text[16];
		memcpy(text, sNumber, sNumberLen);
		text[sNumberLen] = '_';
		text[sNumberLen + 1] = '\0';
		GFX_Text(0, 2, text);
		GFX_Text(0, 3, "MHz");
		GFX_Text(0, 4, sInvalid ? "INVALID" : "0-9  *=point");
		GFX_Text(0, 5, "DOWN=Delete");
		GFX_Text(0, 7, "MENU=OK EXIT=Esc");
		break;
	}
	case CE_NAME:
		DrawHeader("NAME");
		GFX_Text(0, 2, sName);
		GFX_InvertPage(2, (uint8_t)(sCursor * (GFX_CHAR_W + 1)),
		               (uint8_t)(sCursor * (GFX_CHAR_W + 1) + GFX_CHAR_W));
		GFX_Text(0, 4, "Letters: multi-tap");
		GFX_Text(0, 5, "UP/DN=cursor *=del");
		GFX_Text(0, 7, "MENU=Save EXIT=Esc");
		break;
	case CE_DELETE:
		DrawHeader("DELETE");
		GFX_Text(0, 3, "Delete channel?");
		GFX_Text(0, 7, "MENU=Yes EXIT=No");
		break;
	default:
		break;
	}
}

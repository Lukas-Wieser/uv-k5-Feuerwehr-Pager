#include <string.h>

#include "channel.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "radio.h"
#include "settings.h"

#define CHANNEL_MEMORY_BASE 0x0000
#define CHANNEL_MEMORY_SIZE 16
#define CHANNEL_NAME_BASE   0x0F50
#define CHANNEL_ATTRIBUTES_BASE 0x0D60
// Attribute byte (MSB first): scanlist1, scanlist2, compander[2], is_free, band[3]
#define CHANNEL_ATTR_IS_FREE 0x08
// Channel record bytes 11/12 (CHIRP UV-K5 layout): flags1 bit 4 = AM, flags2 bit 1 = narrow
#define CHANNEL_FLAGS_OFFSET 11
#define CHANNEL_FLAG_AM      0x10
#define CHANNEL_FLAG_NARROW  0x02

bool CHANNEL_Read(uint8_t index, RadioChannel_t *channel)
{
	if (!channel || index >= CHANNEL_COUNT) {
		return false;
	}

	uint8_t raw_frequency[4];
	uint8_t raw_name[CHANNEL_NAME_LENGTH];
	uint8_t raw_flags[2];
	uint8_t attributes;
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE,
					  raw_frequency, sizeof(raw_frequency));
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE + CHANNEL_FLAGS_OFFSET,
					  raw_flags, sizeof(raw_flags));
	EEPROM_ReadBuffer(CHANNEL_NAME_BASE + (uint16_t)index * CHANNEL_NAME_LENGTH,
					  raw_name, sizeof(raw_name));
	EEPROM_ReadBuffer(CHANNEL_ATTRIBUTES_BASE + index, &attributes, sizeof(attributes));

	const uint32_t frequency = (uint32_t)raw_frequency[0]
		| ((uint32_t)raw_frequency[1] << 8)
		| ((uint32_t)raw_frequency[2] << 16)
		| ((uint32_t)raw_frequency[3] << 24);
	if ((attributes & CHANNEL_ATTR_IS_FREE) || frequency == 0 || frequency == UINT32_MAX
		|| !RADIO_IsValidFrequency(frequency)) {
		return false;
	}

	channel->frequency = frequency;
	channel->modulation = (raw_flags[0] & CHANNEL_FLAG_AM) ? MOD_AM : MOD_FM;
	channel->bandwidth = (raw_flags[1] & CHANNEL_FLAG_NARROW)
		? BK4819_FILTER_BW_NARROW : BK4819_FILTER_BW_WIDE;
	memset(channel->name, 0, sizeof(channel->name));

	uint8_t length = 0;
	for (uint8_t i = 0; i < CHANNEL_NAME_LENGTH; i++) {
		const uint8_t c = raw_name[i];
		if (c == 0 || c == 0xFF) {
			break;
		}
		if (c >= 0x20 && c <= 0x7E) {
			channel->name[length++] = (char)c;
		} else {
			channel->name[length++] = '?';
		}
	}
	while (length > 0 && channel->name[length - 1] == ' ') {
		channel->name[--length] = '\0';
	}

	return true;
}

bool CHANNEL_ApplyToSettings(uint8_t index, const RadioChannel_t *channel)
{
	const bool changed = gSettings.channel_number != index + 1
		|| gSettings.frequency != channel->frequency
		|| gSettings.modulation != channel->modulation
		|| gSettings.bandwidth != channel->bandwidth;

	gSettings.channel_number = index + 1;
	gSettings.frequency = channel->frequency;
	gSettings.modulation = channel->modulation;
	gSettings.bandwidth = channel->bandwidth;
	return changed;
}

void CHANNEL_FormatMode(const RadioChannel_t *channel, char out[CHANNEL_MODE_TEXT_LENGTH])
{
	const char *modulation = channel->modulation == MOD_AM ? "AM" : "FM";
	const char *bandwidth = channel->bandwidth == BK4819_FILTER_BW_WIDE ? " 25k" : " 12.5k";
	strcpy(out, modulation);
	strcat(out, bandwidth);
}

bool CHANNEL_FindNext(uint8_t start_index, int direction, uint8_t *index, RadioChannel_t *channel)
{
	if (!index || !channel || (direction != 1 && direction != -1)) {
		return false;
	}

	for (uint16_t step = 1; step <= CHANNEL_COUNT; step++) {
		int candidate = (int)start_index + direction * (int)step;
		while (candidate < 0) {
			candidate += CHANNEL_COUNT;
		}
		candidate %= CHANNEL_COUNT;
		if (CHANNEL_Read((uint8_t)candidate, channel)) {
			*index = (uint8_t)candidate;
			return true;
		}
	}

	return false;
}

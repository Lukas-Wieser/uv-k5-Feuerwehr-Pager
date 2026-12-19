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
// Channel record bytes 11/12 (CHIRP UV-K5 layout): flags1 bit 4 = AM, bits 1-0 = offset
// direction (1 plus, 2 minus), flags2 bit 1 = narrow, bits 3-2 = power, bit 0 = reversed.
// Bytes 4-7 hold the offset, 8/9 the RX/TX tone code, 10 the tone types (TX in the high nibble).
#define CHANNEL_FLAGS_OFFSET 11
#define CHANNEL_FLAG_AM      0x10
#define CHANNEL_FLAG_NARROW  0x02
#define CHANNEL_FLAG_SHIFT   0x03
#define CHANNEL_FLAG_REVERSE 0x01
#define CHANNEL_TONE_OFFSET  4
#define CHANNEL_MAX_FREQUENCY 130000000u

bool CHANNEL_Read(uint8_t index, RadioChannel_t *channel)
{
	if (!channel || index >= CHANNEL_COUNT) {
		return false;
	}

	uint8_t raw_frequency[4];
	uint8_t raw_name[CHANNEL_NAME_LENGTH];
	uint8_t raw_flags[2];
	uint8_t raw_tx[7];
	uint8_t attributes;
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE,
					  raw_frequency, sizeof(raw_frequency));
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE + CHANNEL_FLAGS_OFFSET,
					  raw_flags, sizeof(raw_flags));
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE + CHANNEL_TONE_OFFSET,
					  raw_tx, sizeof(raw_tx));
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

	channel->zvei = !(attributes & CHANNEL_ATTR_ZVEI_OFF);
	channel->frequency = frequency;
	channel->modulation = (raw_flags[0] & CHANNEL_FLAG_AM) ? MOD_AM : MOD_FM;
	channel->bandwidth = (raw_flags[1] & CHANNEL_FLAG_NARROW)
		? BK4819_FILTER_BW_NARROW : BK4819_FILTER_BW_WIDE;
	memset(channel->name, 0, sizeof(channel->name));

	// transmit side: raw_tx = offset[4], rx code, tx code, tone types
	const uint32_t offset = (uint32_t)raw_tx[0] | ((uint32_t)raw_tx[1] << 8)
		| ((uint32_t)raw_tx[2] << 16) | ((uint32_t)raw_tx[3] << 24);
	const uint8_t shift = raw_flags[0] & CHANNEL_FLAG_SHIFT;
	channel->tx_frequency = frequency;
	if (shift == 1 || shift == 2) {
		// "minus with offset = frequency" is how CHIRP marks a channel without transmission
		if (offset > CHANNEL_MAX_FREQUENCY || (shift == 2 && offset >= frequency)) {
			channel->tx_frequency = 0;
		} else {
			channel->tx_frequency = shift == 1 ? frequency + offset : frequency - offset;
		}
	}
	channel->tx_power = (raw_flags[1] >> 2) & 3;
	if (channel->tx_power > 2) {
		channel->tx_power = 0;
	}
	const uint8_t tone_type = raw_tx[6] >> 4;
	channel->tx_ctcss = (tone_type == 1 && raw_tx[5] < CHANNEL_CTCSS_COUNT) ? raw_tx[5] + 1 : 0;
	channel->tx_unsupported = tone_type >= 2 || (raw_flags[1] & CHANNEL_FLAG_REVERSE);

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

void CHANNEL_ReadRaw(uint8_t index, ChannelRaw_t *raw)
{
	memset(raw, 0, sizeof(*raw));
	if (index >= CHANNEL_COUNT) {
		return;
	}
	EEPROM_ReadBuffer(CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE,
					  raw->record, sizeof(raw->record));
	EEPROM_ReadBuffer(CHANNEL_NAME_BASE + (uint16_t)index * CHANNEL_NAME_LENGTH,
					  raw->name, sizeof(raw->name));
	EEPROM_ReadBuffer(CHANNEL_ATTRIBUTES_BASE + index, &raw->attributes, 1);

	const uint32_t frequency = (uint32_t)raw->record[0] | ((uint32_t)raw->record[1] << 8)
		| ((uint32_t)raw->record[2] << 16) | ((uint32_t)raw->record[3] << 24);
	raw->used = !(raw->attributes & CHANNEL_ATTR_IS_FREE) && frequency != 0
		&& frequency != UINT32_MAX && RADIO_IsValidFrequency(frequency);
	if (!raw->used) {
		memset(raw, 0, sizeof(*raw));
		const uint32_t defaults = 14500000;   // 145.000 MHz
		memcpy(raw->record, &defaults, sizeof(defaults));
		raw->record[CHANNEL_FLAGS_OFFSET + 1] = CHANNEL_FLAG_NARROW;
	} else {
		for (uint8_t i = 0; i < CHANNEL_NAME_LENGTH; i++) {
			if (raw->name[i] == 0xFF) {
				raw->name[i] = 0;
			}
		}
	}
}

// Stock band numbers of the attribute byte
static uint8_t BandOf(uint32_t frequency)
{
	if (frequency < 10800000) return 0;    // 50 MHz
	if (frequency < 13600000) return 1;    // 108 MHz
	if (frequency < 17400000) return 2;    // 137 MHz
	if (frequency < 35000000) return 3;    // 200 MHz
	if (frequency < 40000000) return 4;    // 350 MHz
	if (frequency < 47000000) return 5;    // 400 MHz
	return 6;                              // 470 MHz
}

void CHANNEL_WriteRaw(uint8_t index, const ChannelRaw_t *raw)
{
	if (index >= CHANNEL_COUNT) {
		return;
	}
	const uint32_t frequency = (uint32_t)raw->record[0] | ((uint32_t)raw->record[1] << 8)
		| ((uint32_t)raw->record[2] << 16) | ((uint32_t)raw->record[3] << 24);

	const uint16_t record_address = CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE;
	EEPROM_WriteBuffer(record_address, raw->record);
	EEPROM_WriteBuffer(record_address + 8, raw->record + 8);

	const uint16_t name_address = CHANNEL_NAME_BASE + (uint16_t)index * CHANNEL_NAME_LENGTH;
	EEPROM_WriteBuffer(name_address, raw->name);
	EEPROM_WriteBuffer(name_address + 8, raw->name + 8);

	// the attribute bytes are written in blocks of eight: keep the neighbours
	uint8_t block[8];
	const uint16_t block_address = CHANNEL_ATTRIBUTES_BASE + (index & ~7u);
	EEPROM_ReadBuffer(block_address, block, sizeof(block));
	block[index & 7u] = (uint8_t)((raw->attributes & 0xF0) | BandOf(frequency));
	EEPROM_WriteBuffer(block_address, block);
}

void CHANNEL_Erase(uint8_t index)
{
	if (index >= CHANNEL_COUNT) {
		return;
	}
	uint8_t blank[16];
	memset(blank, 0xFF, sizeof(blank));
	const uint16_t record_address = CHANNEL_MEMORY_BASE + (uint16_t)index * CHANNEL_MEMORY_SIZE;
	EEPROM_WriteBuffer(record_address, blank);
	EEPROM_WriteBuffer(record_address + 8, blank + 8);
	const uint16_t name_address = CHANNEL_NAME_BASE + (uint16_t)index * CHANNEL_NAME_LENGTH;
	EEPROM_WriteBuffer(name_address, blank);
	EEPROM_WriteBuffer(name_address + 8, blank + 8);

	uint8_t block[8];
	const uint16_t block_address = CHANNEL_ATTRIBUTES_BASE + (index & ~7u);
	EEPROM_ReadBuffer(block_address, block, sizeof(block));
	block[index & 7u] = 0xFF;
	EEPROM_WriteBuffer(block_address, block);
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
	// AM, WFM (wide, 25 kHz) or NFM (narrow, 12.5 kHz and below)
	if (channel->modulation == MOD_AM)
		strcpy(out, "AM");
	else
		strcpy(out, channel->bandwidth == BK4819_FILTER_BW_WIDE ? "WFM" : "NFM");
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

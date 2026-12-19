#ifndef CHANNEL_H
#define CHANNEL_H

#include <stdbool.h>
#include <stdint.h>

#define CHANNEL_COUNT 200
#define CHANNEL_NAME_LENGTH 16

#define CHANNEL_MODE_TEXT_LENGTH 9   // "NFM" plus "  SQ3"
#define CHANNEL_CTCSS_COUNT 50

typedef struct {
	uint32_t frequency;
	uint8_t modulation;   // Modulation_t
	uint8_t bandwidth;    // BK4819_FilterBandwidth_t
	char name[CHANNEL_NAME_LENGTH + 1];

	// Transmit settings of the CHIRP memory
	uint32_t tx_frequency;   // receive frequency plus/minus the offset; 0 = no transmission
	uint8_t  tx_power;       // 0 low, 1 mid, 2 high
	uint8_t  tx_ctcss;       // 0 = no tone, otherwise index + 1 in the CTCSS table
	bool     tx_unsupported; // DCS tone or reversed frequencies: cannot be transmitted
	bool     zvei;           // ZVEI tones are decoded on this channel (attribute bit 5 clear)
} RadioChannel_t;

bool CHANNEL_Read(uint8_t index, RadioChannel_t *channel);

// The memory as stored (CHIRP UV-K5 layout), for the channel editor. A free memory is
// returned with defaults (145.000 MHz, FM, narrow) and used = false.
typedef struct {
	uint8_t record[16];                 // frequency, offset, tones, flags
	uint8_t name[CHANNEL_NAME_LENGTH];  // zero padded
	uint8_t attributes;
	bool    used;
} ChannelRaw_t;

// Attribute bit 5 (CHIRP "compander", not used by this firmware): set = no ZVEI on this channel
#define CHANNEL_ATTR_ZVEI_OFF 0x20

void CHANNEL_ReadRaw(uint8_t index, ChannelRaw_t *raw);
void CHANNEL_WriteRaw(uint8_t index, const ChannelRaw_t *raw);   // marks the memory as used
void CHANNEL_Erase(uint8_t index);
bool CHANNEL_FindNext(uint8_t start_index, int direction, uint8_t *index, RadioChannel_t *channel);

// Copy a channel's tuning (number, frequency, modulation, bandwidth) into gSettings.
// Returns true if anything changed. The caller saves and re-tunes.
bool CHANNEL_ApplyToSettings(uint8_t index, const RadioChannel_t *channel);

// "FM 12.5k" / "AM 25k"
void CHANNEL_FormatMode(const RadioChannel_t *channel, char out[CHANNEL_MODE_TEXT_LENGTH]);

#endif

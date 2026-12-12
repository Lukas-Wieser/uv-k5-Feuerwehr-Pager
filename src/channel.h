#ifndef CHANNEL_H
#define CHANNEL_H

#include <stdbool.h>
#include <stdint.h>

#define CHANNEL_COUNT 200
#define CHANNEL_NAME_LENGTH 16

#define CHANNEL_MODE_TEXT_LENGTH 9   // "FM 12.5k" plus terminator

typedef struct {
	uint32_t frequency;
	uint8_t modulation;   // Modulation_t
	uint8_t bandwidth;    // BK4819_FilterBandwidth_t
	char name[CHANNEL_NAME_LENGTH + 1];
} RadioChannel_t;

bool CHANNEL_Read(uint8_t index, RadioChannel_t *channel);
bool CHANNEL_FindNext(uint8_t start_index, int direction, uint8_t *index, RadioChannel_t *channel);

// Copy a channel's tuning (number, frequency, modulation, bandwidth) into gSettings.
// Returns true if anything changed. The caller saves and re-tunes.
bool CHANNEL_ApplyToSettings(uint8_t index, const RadioChannel_t *channel);

// "FM 12.5k" / "AM 25k"
void CHANNEL_FormatMode(const RadioChannel_t *channel, char out[CHANNEL_MODE_TEXT_LENGTH]);

#endif

#ifndef ZVEI_H
#define ZVEI_H

#include <stdbool.h>
#include <stdint.h>

// ZVEI (Zurueckforderungs-Fernmelde-Einheit) 5-tone decoding
// Used for pager/alarm reception in German speaking countries

// Standard ZVEI tone frequencies in Hz
#define ZVEI_FREQ_1981  1981
#define ZVEI_FREQ_1124  1124
#define ZVEI_FREQ_1197  1197
#define ZVEI_FREQ_1275  1275
#define ZVEI_FREQ_1358  1358
#define ZVEI_FREQ_1440  1440
#define ZVEI_FREQ_1550  1550

// 5-tone sequence: each tone 80-150ms, with ~20ms pauses
#define ZVEI_TONE_DURATION_MIN_MS   80
#define ZVEI_TONE_DURATION_MAX_MS  150
#define ZVEI_PAUSE_DURATION_MAX_MS  50
#define ZVEI_FREQ_TOLERANCE_PCT      2  // ±2% frequency tolerance

// 5-tone code is a sequence of 5 frequencies from the list above
typedef struct {
	uint16_t tone1;  // frequency 1 (Hz)
	uint16_t tone2;  // frequency 2 (Hz)
	uint16_t tone3;  // frequency 3 (Hz)
	uint16_t tone4;  // frequency 4 (Hz)
	uint16_t tone5;  // frequency 5 (Hz)
} ZVEI_Code_t;

typedef enum {
	ZVEI_STATE_IDLE,
	ZVEI_STATE_DETECTING,
	ZVEI_STATE_DETECTED,
	ZVEI_STATE_ERROR
} ZVEI_State_t;

// Detector instance - stores ongoing detection state
typedef struct {
	ZVEI_State_t state;
	uint32_t current_freq_hz;
	uint32_t tone_start_tick_10ms;
	uint8_t  detected_tones;      // counter 0-5
	uint16_t detected_code[5];    // the 5 detected frequencies
} ZVEI_Detector_t;

// Initialize ZVEI detector
void ZVEI_Init(void);

// Feed audio samples to detector (called from audio input interrupt)
// data: audio sample buffer
// count: number of samples
// sample_rate: samples per second (e.g., 8000, 16000)
void ZVEI_ProcessAudioSamples(const int16_t *data, uint16_t count, uint16_t sample_rate);

// Check if a detected sequence matches the target code
// Returns true if a match is found
bool ZVEI_MatchesCode(const ZVEI_Code_t *target_code);

// Reset detector state
void ZVEI_Reset(void);

// Get current detector state
ZVEI_State_t ZVEI_GetState(void);

// Get the last detected 5-tone sequence (if any)
bool ZVEI_GetDetectedCode(ZVEI_Code_t *out_code);

#endif

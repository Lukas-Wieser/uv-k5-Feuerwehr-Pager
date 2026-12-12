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

#define ZVEI_FREQ_1060  1060
#define ZVEI_FREQ_1160  1160
#define ZVEI_FREQ_1270  1270
#define ZVEI_FREQ_1400  1400
#define ZVEI_FREQ_1530  1530
#define ZVEI_FREQ_1670  1670
#define ZVEI_FREQ_1830  1830
#define ZVEI_FREQ_2000  2000
#define ZVEI_FREQ_2200  2200
#define ZVEI_FREQ_2400  2400
#define ZVEI_FREQ_2600  2600

// Tone timing is handled by the BK4819 decoder, not filtered in this module.
// The supplied generator emits 70 ms tones and about 600 ms between IDs.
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

// Feed hardware-decoded 5-tone symbols to the detector.
// index is 0-10 for the ZVEI frequencies 1060-2600 Hz.
// Repeated consecutive hits are ignored. The last five symbols form a sliding
// window; every time it is full the state becomes ZVEI_STATE_DETECTED.
void ZVEI_ProcessDetectedToneIndex(uint8_t tone_index);

// Mark the current full window as checked. The window is kept, so the next
// symbol slides it by one position and can complete a code.
void ZVEI_Consume(void);

// Advance timing by one 10 ms tick; the window is dropped after a pause.
void ZVEI_Tick10ms(void);

// Check if a detected sequence matches the target code
// Returns true if a match is found
bool ZVEI_MatchesCode(const ZVEI_Code_t *target_code);

// Reset detector state
void ZVEI_Reset(void);

// Get current detector state
ZVEI_State_t ZVEI_GetState(void);

// Get the last detected 5-tone sequence (if any)
bool ZVEI_GetDetectedCode(ZVEI_Code_t *out_code);

// Convert a ZVEI digit (0-9 or 10 for R) to tone frequency.
uint16_t ZVEI_DigitToFrequency(uint8_t digit);

// Convert a five-character ZVEI code such as "30108" or "3R108".
bool ZVEI_CodeFromDigits(const char digits[5], ZVEI_Code_t *out_code);

// Same for five symbol values (0-9, 10 = R). A symbol equal to the previously sent tone
// is replaced by the R tone, as the sender does for repeated digits (30112 -> 301R2).
void ZVEI_CodeFromValues(const uint8_t values[5], ZVEI_Code_t *out_code);

#endif

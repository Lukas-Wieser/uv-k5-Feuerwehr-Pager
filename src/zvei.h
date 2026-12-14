#ifndef ZVEI_H
#define ZVEI_H

#include <stdbool.h>
#include <stdint.h>

// ZVEI (Zurueckforderungs-Fernmelde-Einheit) 5-tone decoding
// Used for pager/alarm reception in German speaking countries

// A symbol is a ZVEI digit 0-9 or ZVEI_SYMBOL_R (repeat tone, 2600 Hz). The BK4819
// reports symbols as an index into its tone list (1060 Hz ... 2600 Hz); this module
// converts them, so codes are compared as plain values and never as frequencies.
#define ZVEI_SYMBOL_R       10
#define ZVEI_CODE_LENGTH    5
#define ZVEI_TONE_COUNT     11

// Timing of the hardware decoded symbol stream, in 10 ms ticks. The sender uses 70 ms per
// tone, so consecutive symbols start about 7 ticks apart. The chip only reports a change of
// symbol, so the spacing is measured between the first reports of two different symbols.
// The limits are deliberately loose; they only reject clearly wrong streams.
#define ZVEI_MIN_SYMBOL_TICKS   3   // closer than 30 ms: transition glitch, ignored
#define ZVEI_MAX_SYMBOL_TICKS   15  // further apart than 150 ms: not one sequence
#define ZVEI_MAX_SEQUENCE_TICKS 45  // first to last symbol of one sequence, nominal 28

// A five-tone code as sent over the air: values 0-9 or ZVEI_SYMBOL_R.
typedef struct {
	uint8_t symbol[ZVEI_CODE_LENGTH];
} ZVEI_Code_t;

typedef enum {
	ZVEI_STATE_IDLE,
	ZVEI_STATE_DETECTING,
	ZVEI_STATE_DETECTED
} ZVEI_State_t;

// Detector instance - stores ongoing detection state
typedef struct {
	ZVEI_State_t state;
	uint8_t  detected_tones;                   // counter 0-5
	uint8_t  symbol[ZVEI_CODE_LENGTH];         // the last detected symbols, oldest first
	uint16_t start_tick[ZVEI_CODE_LENGTH];     // tick of the first report of each symbol
} ZVEI_Detector_t;

// Initialize ZVEI detector
void ZVEI_Init(void);

// Feed hardware-decoded 5-tone symbols to the detector.
// index is 0-10 for the ZVEI frequencies 1060-2600 Hz.
// Repeated consecutive hits are ignored. The last five symbols form a sliding
// window; every time it is full and fits the timing limits the state becomes
// ZVEI_STATE_DETECTED.
void ZVEI_ProcessDetectedToneIndex(uint8_t tone_index);

// Mark the current full window as checked. The window is kept, so the next
// symbol slides it by one position and can complete a code.
void ZVEI_Consume(void);

// Advance timing by one 10 ms tick (also needed for the symbol timing); the window is
// dropped after a pause. Call it on every tick while symbols are being fed.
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

// Convert a five-character ZVEI code such as "30108" or "3R108".
bool ZVEI_CodeFromDigits(const char digits[5], ZVEI_Code_t *out_code);

// Same for five symbol values (0-9, 10 = R). A symbol equal to the previously sent tone
// is replaced by the R tone, as the sender does for repeated digits (30112 -> 301R2).
void ZVEI_CodeFromValues(const uint8_t values[5], ZVEI_Code_t *out_code);

#endif

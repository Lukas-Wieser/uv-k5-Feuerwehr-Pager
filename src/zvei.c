// ZVEI 5-tone pager sequence detection
//
// ZVEI (Zurueckforderungs-Fernmelde-Einheit) is a signaling system used in
// Germany for pagers and emergency services. It uses sequences of 5 tones,
// each with a specific frequency.
//
// The BK4819 supplies decoded symbols; this module assembles and matches them.
// The supplied generator uses 70 ms per tone and about 600 ms between IDs.
//
// The last five distinct symbols are kept in a sliding window, so a stray
// symbol caused by noise or a tone transition only delays detection instead
// of shifting every later symbol out of position. Every symbol carries the tick of its
// first report; symbols that arrive too close together, too far apart or spread over too
// long a time never form a code (see the ZVEI_*_TICKS limits in zvei.h).

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "zvei.h"

// Global detector state
static ZVEI_Detector_t sDetector;
static uint16_t sNowTicks;   // free running, only differences are used

// BK4819 symbol index (tones sorted by frequency, 1060 ... 2600 Hz) to ZVEI symbol
static const uint8_t sIndexToSymbol[ZVEI_TONE_COUNT] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 0, ZVEI_SYMBOL_R
};

void ZVEI_Init(void)
{
    ZVEI_Reset();
}

static void RestartWindow(uint8_t symbol)
{
    sDetector.detected_tones = 1;
    sDetector.symbol[0] = symbol;
    sDetector.start_tick[0] = sNowTicks;
    sDetector.state = ZVEI_STATE_DETECTING;
}

void ZVEI_ProcessDetectedToneIndex(uint8_t tone_index)
{
    if (tone_index >= ZVEI_TONE_COUNT) {
        return;
    }
    const uint8_t symbol = sIndexToSymbol[tone_index];
    uint8_t count = sDetector.detected_tones;

    if (count == 0) {
        RestartWindow(symbol);
        return;
    }

    // The decoder may report one long tone several times; a real repeated
    // digit is sent as the R tone.
    if (sDetector.symbol[count - 1] == symbol) {
        return;
    }

    const uint16_t gap = (uint16_t)(sNowTicks - sDetector.start_tick[count - 1]);
    if (gap < ZVEI_MIN_SYMBOL_TICKS) {
        return;                     // transition glitch between two tones
    }
    if (gap > ZVEI_MAX_SYMBOL_TICKS) {
        RestartWindow(symbol);      // too late for the same sequence
        return;
    }

    if (count == ZVEI_CODE_LENGTH) {
        memmove(&sDetector.symbol[0], &sDetector.symbol[1], ZVEI_CODE_LENGTH - 1);
        memmove(&sDetector.start_tick[0], &sDetector.start_tick[1],
                (ZVEI_CODE_LENGTH - 1) * sizeof(sDetector.start_tick[0]));
        count = ZVEI_CODE_LENGTH - 1;
    }
    sDetector.symbol[count] = symbol;
    sDetector.start_tick[count] = sNowTicks;
    sDetector.detected_tones = ++count;

    sDetector.state = ZVEI_STATE_DETECTING;
    if (count == ZVEI_CODE_LENGTH
        && (uint16_t)(sNowTicks - sDetector.start_tick[0]) <= ZVEI_MAX_SEQUENCE_TICKS) {
        sDetector.state = ZVEI_STATE_DETECTED;
    }
}

void ZVEI_Tick10ms(void)
{
    sNowTicks++;

    // Nothing arrived for longer than one symbol may take: the sequence is over
    if (sDetector.detected_tones > 0
        && (uint16_t)(sNowTicks - sDetector.start_tick[sDetector.detected_tones - 1])
               > ZVEI_MAX_SYMBOL_TICKS) {
        ZVEI_Reset();
    }
}

void ZVEI_Consume(void)
{
    if (sDetector.state == ZVEI_STATE_DETECTED) {
        sDetector.state = ZVEI_STATE_DETECTING;
    }
}

bool ZVEI_MatchesCode(const ZVEI_Code_t *target_code)
{
    if (!target_code || sDetector.state != ZVEI_STATE_DETECTED
        || sDetector.detected_tones != ZVEI_CODE_LENGTH) {
        return false;
    }
    return memcmp(sDetector.symbol, target_code->symbol, ZVEI_CODE_LENGTH) == 0;
}

bool ZVEI_CodeFromDigits(const char digits[5], ZVEI_Code_t *out_code)
{
    if (!digits || !out_code) {
        return false;
    }

    uint8_t values[ZVEI_CODE_LENGTH];
    for (uint8_t i = 0; i < ZVEI_CODE_LENGTH; i++) {
        char digit = digits[i];
        if (digit >= '0' && digit <= '9') {
            values[i] = (uint8_t)(digit - '0');
        } else if (digit == 'R' || digit == 'r') {
            values[i] = ZVEI_SYMBOL_R;
        } else {
            return false;
        }
    }

    ZVEI_CodeFromValues(values, out_code);
    return true;
}

void ZVEI_CodeFromValues(const uint8_t values[5], ZVEI_Code_t *out_code)
{
    // A digit that repeats the previously sent tone is sent as the R tone (ZVEI
    // rule), e.g. 30112 goes out as 301R2 and 30111 as 301R1: the comparison is
    // against the tone actually sent, so two R tones never follow each other.
    uint8_t previous = 0xFF;

    for (uint8_t i = 0; i < ZVEI_CODE_LENGTH; i++) {
        const uint8_t sent = values[i] == previous ? ZVEI_SYMBOL_R : values[i];
        out_code->symbol[i] = sent;
        previous = sent;
    }
}

void ZVEI_Reset(void)
{
    memset(&sDetector, 0, sizeof(sDetector));
    sDetector.state = ZVEI_STATE_IDLE;
}

ZVEI_State_t ZVEI_GetState(void)
{
    return sDetector.state;
}

bool ZVEI_GetDetectedCode(ZVEI_Code_t *out_code)
{
    if (!out_code || sDetector.detected_tones != ZVEI_CODE_LENGTH) {
        return false;
    }
    memcpy(out_code->symbol, sDetector.symbol, ZVEI_CODE_LENGTH);
    return true;
}

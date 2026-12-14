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
// of shifting every later symbol out of position.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "zvei.h"

// Global detector state
static ZVEI_Detector_t sDetector = {
    .state = ZVEI_STATE_IDLE,
};
static uint16_t sToneTimeoutTicks;

// Longest pause between two accepted symbols before the window is discarded.
#define ZVEI_SYMBOL_TIMEOUT_TICKS 30  // 300 ms

void ZVEI_Init(void)
{
    memset(&sDetector, 0, sizeof(sDetector));
    sDetector.state = ZVEI_STATE_IDLE;
    sToneTimeoutTicks = 0;
}

void ZVEI_ProcessDetectedToneIndex(uint8_t tone_index)
{
    static const uint16_t frequencies[11] = {
        ZVEI_FREQ_1060, ZVEI_FREQ_1160, ZVEI_FREQ_1270,
        ZVEI_FREQ_1400, ZVEI_FREQ_1530, ZVEI_FREQ_1670,
        ZVEI_FREQ_1830, ZVEI_FREQ_2000, ZVEI_FREQ_2200,
        ZVEI_FREQ_2400, ZVEI_FREQ_2600
    };

    if (tone_index >= 11) {
        return;
    }

    // The decoder may report one long tone several times; a real repeated
    // digit is sent as the R tone.
    if (sDetector.detected_tones > 0
        && sDetector.detected_code[sDetector.detected_tones - 1] == frequencies[tone_index]) {
        return;
    }

    if (sDetector.detected_tones == 5) {
        for (uint8_t i = 1; i < 5; i++) {
            sDetector.detected_code[i - 1] = sDetector.detected_code[i];
        }
        sDetector.detected_tones = 4;
    }

    sDetector.detected_code[sDetector.detected_tones++] = frequencies[tone_index];
    sDetector.current_freq_hz = frequencies[tone_index];
    sDetector.state = sDetector.detected_tones == 5
        ? ZVEI_STATE_DETECTED
        : ZVEI_STATE_DETECTING;
    sToneTimeoutTicks = ZVEI_SYMBOL_TIMEOUT_TICKS;
}

void ZVEI_Tick10ms(void)
{
    if (sToneTimeoutTicks == 0) {
        return;
    }

    if (--sToneTimeoutTicks == 0) {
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
    if (!target_code || sDetector.state != ZVEI_STATE_DETECTED) {
        return false;
    }

    const uint16_t target_tones[5] = {
        target_code->tone1, target_code->tone2, target_code->tone3,
        target_code->tone4, target_code->tone5,
    };

    if (sDetector.detected_tones != 5) {
        return false;
    }

    for (int i = 0; i < 5; i++) {
        uint16_t detected = sDetector.detected_code[i];
        uint16_t target = target_tones[i];
        
        uint16_t tolerance = target * ZVEI_FREQ_TOLERANCE_PCT / 100;
        if (detected < target - tolerance || detected > target + tolerance) {
            return false;
        }
    }
    
    return true;
}

uint16_t ZVEI_DigitToFrequency(uint8_t digit)
{
    static const uint16_t frequencies[11] = {
        ZVEI_FREQ_2400, ZVEI_FREQ_1060, ZVEI_FREQ_1160,
        ZVEI_FREQ_1270, ZVEI_FREQ_1400, ZVEI_FREQ_1530,
        ZVEI_FREQ_1670, ZVEI_FREQ_1830, ZVEI_FREQ_2000,
        ZVEI_FREQ_2200, ZVEI_FREQ_2600
    };

    return digit < 11 ? frequencies[digit] : 0;
}

bool ZVEI_CodeFromDigits(const char digits[5], ZVEI_Code_t *out_code)
{
    if (!digits || !out_code) {
        return false;
    }

    uint8_t values[5];
    for (uint8_t i = 0; i < 5; i++) {
        char digit = digits[i];
        if (digit >= '0' && digit <= '9') {
            values[i] = (uint8_t)(digit - '0');
        } else if (digit == 'R' || digit == 'r') {
            values[i] = 10;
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
    uint16_t tones[5];
    uint8_t previous = 0xFF;

    for (uint8_t i = 0; i < 5; i++) {
        const uint8_t sent = values[i] == previous ? 10 : values[i];
        tones[i] = ZVEI_DigitToFrequency(sent);
        previous = sent;
    }

    out_code->tone1 = tones[0];
    out_code->tone2 = tones[1];
    out_code->tone3 = tones[2];
    out_code->tone4 = tones[3];
    out_code->tone5 = tones[4];
}

void ZVEI_Reset(void)
{
    memset(&sDetector, 0, sizeof(sDetector));
    sDetector.state = ZVEI_STATE_IDLE;
    sToneTimeoutTicks = 0;
}

ZVEI_State_t ZVEI_GetState(void)
{
    return sDetector.state;
}

bool ZVEI_GetDetectedCode(ZVEI_Code_t *out_code)
{
    if (!out_code || sDetector.detected_tones != 5) {
        return false;
    }
    
    out_code->tone1 = sDetector.detected_code[0];
    out_code->tone2 = sDetector.detected_code[1];
    out_code->tone3 = sDetector.detected_code[2];
    out_code->tone4 = sDetector.detected_code[3];
    out_code->tone5 = sDetector.detected_code[4];
    
    return true;
}

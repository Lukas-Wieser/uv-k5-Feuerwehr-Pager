// ZVEI 5-tone pager sequence detection
//
// ZVEI (Zurueckforderungs-Fernmelde-Einheit) is a signaling system used in
// Germany for pagers and emergency services. It uses sequences of 5 tones,
// each with a specific frequency.
//
// Frequencies: 1981, 1124, 1197, 1275, 1358, 1440, 1550 Hz
// Duration: 80-150 ms per tone, with ~20 ms pauses

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "zvei.h"

// Global detector state
static ZVEI_Detector_t sDetector = {
    .state = ZVEI_STATE_IDLE,
};

void ZVEI_Init(void)
{
    memset(&sDetector, 0, sizeof(sDetector));
    sDetector.state = ZVEI_STATE_IDLE;
}

void ZVEI_ProcessAudioSamples(const int16_t *data, uint16_t count, uint16_t sample_rate)
{
    // Placeholder: Actual 5-tone detection would go here
    (void)data;
    (void)count;
    (void)sample_rate;
}

bool ZVEI_MatchesCode(const ZVEI_Code_t *target_code)
{
    if (!target_code || sDetector.state != ZVEI_STATE_DETECTED) {
        return false;
    }

    if (sDetector.detected_tones != 5) {
        return false;
    }

    for (int i = 0; i < 5; i++) {
        uint16_t detected = sDetector.detected_code[i];
        uint16_t target = (&target_code->tone1)[i];
        
        uint16_t tolerance = target * ZVEI_FREQ_TOLERANCE_PCT / 100;
        if (detected < target - tolerance || detected > target + tolerance) {
            return false;
        }
    }
    
    return true;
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

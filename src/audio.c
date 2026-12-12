// Audio output driver for alarm sounds
//
// Uses BK4819 built-in audio capabilities for tone and siren generation
// No math.h dependency; uses pre-calculated frequency tables

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "driver/bk4819.h"
#include "driver/systick.h"

typedef enum {
    AUDIO_STATE_IDLE,
    AUDIO_STATE_TONE,
    AUDIO_STATE_SIREN,
} AudioState_t;

typedef struct {
    AudioState_t state;
    uint16_t freq;
    uint32_t duration_ms;
    uint32_t elapsed_ms;
    uint8_t  siren_pattern;    // 0 = woop, 1 = wail
    bool     is_looping;
} AudioContext_t;

static AudioContext_t sAudio = {
    .state = AUDIO_STATE_IDLE,
};

void AUDIO_Init(void)
{
    memset(&sAudio, 0, sizeof(sAudio));
    sAudio.state = AUDIO_STATE_IDLE;
}

void AUDIO_PlayTone(uint16_t freq, uint16_t duration_ms)
{
    // Set beep mode in BK4819
    BK4819_SetAF(BK4819_AF_BEEP);
    
    // Store context for tick handler
    sAudio.state = AUDIO_STATE_TONE;
    sAudio.freq = freq;
    sAudio.duration_ms = duration_ms;
    sAudio.elapsed_ms = 0;
    sAudio.is_looping = false;
}

void AUDIO_PlaySiren(uint8_t pattern, uint16_t duration_ms)
{
    // Set beep mode in BK4819
    BK4819_SetAF(BK4819_AF_BEEP);
    
    // Store context for tick handler
    sAudio.state = AUDIO_STATE_SIREN;
    sAudio.siren_pattern = pattern;
    sAudio.duration_ms = duration_ms;
    sAudio.elapsed_ms = 0;
    sAudio.is_looping = false;
}

void AUDIO_Stop(void)
{
    // Switch back to FM mode (normal RX audio)
    BK4819_SetAF(BK4819_AF_FM);
    
    sAudio.state = AUDIO_STATE_IDLE;
    sAudio.elapsed_ms = 0;
}

bool AUDIO_IsPlaying(void)
{
    return (sAudio.state != AUDIO_STATE_IDLE);
}

// Called every 10ms from main tick
void AUDIO_Tick10ms(void)
{
    if (sAudio.state == AUDIO_STATE_IDLE) {
        return;
    }
    
    sAudio.elapsed_ms += 10;
    
    if (sAudio.state == AUDIO_STATE_TONE) {
        if (sAudio.elapsed_ms >= sAudio.duration_ms) {
            AUDIO_Stop();
        }
    } else if (sAudio.state == AUDIO_STATE_SIREN) {
        // Siren alternates between two frequencies
        // Pattern 0: 800/1200 Hz alternating every 100ms (woop)
        // Pattern 1: continuous sweep effect (simplified to alternating)
        
        uint32_t cycle_pos = (sAudio.elapsed_ms / 100) % 2;
        
        if (cycle_pos == 0) {
            sAudio.freq = 800;
        } else {
            sAudio.freq = 1200;
        }
        
        if (sAudio.elapsed_ms >= sAudio.duration_ms) {
            AUDIO_Stop();
        }
    }
}

uint16_t AUDIO_GetCurrentFreq(void)
{
    return sAudio.freq;
}

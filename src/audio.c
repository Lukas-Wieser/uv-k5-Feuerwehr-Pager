// Audio output driver for alarm sounds
//
// Uses BK4819 built-in audio capabilities for tone and siren generation
// No math.h dependency; uses pre-calculated frequency tables

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "board.h"
#include "driver/bk4819.h"
#include "driver/systick.h"
#include "radio.h"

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

// Woop: rising sweep 600..1400 Hz every 400 ms. Wail: slow up/down sweep over 3 s.
static uint16_t SirenFrequency(uint8_t pattern, uint32_t elapsed_ms)
{
    if (pattern == 0) {
        return (uint16_t)(600 + (elapsed_ms % 400) * 2);
    }

    const uint32_t phase = elapsed_ms % 3000;
    const uint32_t ramp = phase < 1500 ? phase : 3000 - phase;
    return (uint16_t)(600 + ramp * 8 / 15);
}

void AUDIO_Init(void)
{
    memset(&sAudio, 0, sizeof(sAudio));
    sAudio.state = AUDIO_STATE_IDLE;
}

void AUDIO_PlayTone(uint16_t freq, uint16_t duration_ms)
{
    sAudio.state = AUDIO_STATE_TONE;
    sAudio.freq = freq;
    sAudio.duration_ms = duration_ms;
    sAudio.elapsed_ms = 0;
    sAudio.is_looping = false;

    BOARD_SetAudioAmp(true);
    BK4819_StartTone(freq);
}

void AUDIO_PlaySiren(uint8_t pattern, uint16_t duration_ms)
{
    sAudio.state = AUDIO_STATE_SIREN;
    sAudio.siren_pattern = pattern;
    sAudio.duration_ms = duration_ms;
    sAudio.elapsed_ms = 0;
    sAudio.is_looping = false;
    sAudio.freq = SirenFrequency(pattern, 0);

    BOARD_SetAudioAmp(true);
    BK4819_StartTone(sAudio.freq);
}

void AUDIO_Stop(void)
{
    if (sAudio.state == AUDIO_STATE_IDLE) {
        return;
    }

    sAudio.state = AUDIO_STATE_IDLE;
    sAudio.elapsed_ms = 0;

    BK4819_StopTone();
    RADIO_RestoreAudio();   // amplifier and AF path back to what RX wants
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
        if (sAudio.duration_ms != 0 && sAudio.elapsed_ms >= sAudio.duration_ms) {
            AUDIO_Stop();
        }
    } else if (sAudio.state == AUDIO_STATE_SIREN) {
        const uint16_t freq = SirenFrequency(sAudio.siren_pattern, sAudio.elapsed_ms);
        if (freq != sAudio.freq) {
            sAudio.freq = freq;
            BK4819_SetToneFrequency(freq);
        }

        if (sAudio.duration_ms != 0 && sAudio.elapsed_ms >= sAudio.duration_ms) {
            AUDIO_Stop();
        }
    }
}

uint16_t AUDIO_GetCurrentFreq(void)
{
    return sAudio.freq;
}

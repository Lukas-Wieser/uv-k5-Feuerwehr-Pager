#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include <stdint.h>

// Audio output driver for alarm sounds and tones

// Initialize audio output system (DAC, speaker control, etc.)
void AUDIO_Init(void);

// Start playing a simple tone
// freq: frequency in Hz (e.g., 440, 880, 1000)
// duration_ms: how long to play (0 = loop indefinitely until stop)
void AUDIO_PlayTone(uint16_t freq, uint16_t duration_ms);

// Same tone as a beep: AUDIO_BEEP_ON_MS on, AUDIO_BEEP_OFF_MS off, repeated. The receiver
// listens again in every pause.
#define AUDIO_BEEP_ON_MS  500
#define AUDIO_BEEP_OFF_MS 500
void AUDIO_PlayBeepTone(uint16_t freq, uint16_t duration_ms);

// Start playing a siren pattern
// pattern: 0 = woop-woop, 1 = continuous wail
// duration_ms: how long to play (0 = loop indefinitely)
void AUDIO_PlaySiren(uint8_t pattern, uint16_t duration_ms);

// Stop current audio playback
void AUDIO_Stop(void);

// Poll audio system (call every 10ms) - maintains playback state
void AUDIO_Tick10ms(void);

// Is audio currently playing?
bool AUDIO_IsPlaying(void);

// Get remaining playback time in 10ms ticks (0 if not looping)
uint32_t AUDIO_GetRemainingTicks(void);

// Set output volume (0-100)
void AUDIO_SetVolume(uint8_t vol);

#endif

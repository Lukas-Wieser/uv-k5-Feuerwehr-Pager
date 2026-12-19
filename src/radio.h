#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>

#include "channel.h"

// All frequencies are in 10 Hz units (14550000 = 145.500 MHz).

#define RADIO_STEP_COUNT         9
#define RADIO_DEFAULT_STEP_INDEX 6   // 12.5 kHz

extern const uint16_t RADIO_STEP_TABLE[RADIO_STEP_COUNT];

bool RADIO_IsValidFrequency(uint32_t f);

void RADIO_Init(void);      // power up the BK4819 and apply gSettings
void RADIO_Apply(void);     // re-tune after any change to gSettings
void RADIO_Poll(void);      // call every 10 ms: updates RSSI squelch and services tone IRQs

void RADIO_SetMonitor(bool on);   // force audio open regardless of squelch
bool RADIO_IsAudioOpen(void);
bool RADIO_IsSquelchOpen(void);   // RSSI squelch state; always true when the squelch level is 0
// FM broadcast radio (fm.c): the pager channel stays silent while it plays; the amplifier
// belongs to the radio as long as RADIO_SetFmAmp(true)
void RADIO_ApplyVolume(void);   // pager volume setting -> receive and alarm tone level
void RADIO_SetFm(bool active);
void RADIO_SetFmAmp(bool on);
bool RADIO_IsFm(void);
// Dual watch: a second channel (admin menu) is listened to alternately while both are quiet.
// True while the receiver is on the second channel.
bool RADIO_IsDualWatchSecond(void);
bool RADIO_IsDualWatchActive(void);   // a valid second channel is set
uint16_t RADIO_CtcssTenthHz(uint8_t index);   // CTCSS tone of the memory table in 0.1 Hz
void RADIO_RestoreAudio(void);   // re-apply AF path and amplifier after a tone ended
bool RADIO_IsMonitoring(void);

// Transmit with the settings of the CHIRP memory (offset, CTCSS, power; only 136-174 and
// 400-470 MHz, at most 60 s at a time). The caller
// decides when it is allowed (TX mode and PIN, see app.c).
typedef enum {
    RADIO_TX_OK,
    RADIO_TX_BLOCKED,          // alarm sound, time limit hit, ...
    RADIO_TX_BAD_FREQUENCY,    // the tuned channel is outside the TX bands
    RADIO_TX_NO_CALIBRATION,   // no power calibration in the EEPROM
    RADIO_TX_UNSUPPORTED,      // DCS tone, reversed frequencies or not FM
} RadioTxResult_t;

bool RADIO_IsTxFrequency(uint32_t f);
RadioTxResult_t RADIO_TxStart(const RadioChannel_t *channel);   // settings of the tuned channel
void RADIO_TxStop(void);          // also at the release of PTT after a time limit
bool RADIO_IsTransmitting(void);

int16_t RADIO_GetRSSI_dBm(void);   // last value while the receiver sleeps

// Receiver power saving (setting "RX power save"): the application allows it while nobody
// uses the radio (display dark, no menu). RADIO_IsSleeping() is true between listening
// windows; do not touch the BK4819 or start a tone then.
void RADIO_SetPowerSaveAllowed(bool allowed);
bool RADIO_IsSleeping(void);

#endif

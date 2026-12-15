// BK1080 broadcast FM receiver (I2C address 0x80) of the UV-K5.
// Register values follow the well-known initialisation of the stock firmware (see the
// Apache-2.0 projects DualTachyon/uv-k5-firmware and egzumer/uv-k5-firmware-custom).

#ifndef DRIVER_BK1080_H
#define DRIVER_BK1080_H

#include <stdbool.h>
#include <stdint.h>

// Frequencies are in 100 kHz units (987 = 98.7 MHz); the supported range is 87.5 - 108 MHz
#define BK1080_FREQ_MIN 875
#define BK1080_FREQ_MAX 1080

void BK1080_PowerDown(void);                 // chip off, also the state after reset
void BK1080_PowerUp(uint16_t frequency);     // initialise (first time) and tune, audible
void BK1080_SetFrequency(uint16_t frequency);
void BK1080_Mute(bool mute);

typedef struct {
    uint8_t rssi;       // 0..255
    uint8_t snr;        // 0..15
    int16_t deviation;  // frequency error, signed
    bool    afc_railed;
} BK1080_Status_t;

void BK1080_ReadStatus(BK1080_Status_t *status);
// Station detection as in the stock firmware: enough signal, no AFC rail, small frequency error
bool BK1080_IsStation(const BK1080_Status_t *status);

#endif

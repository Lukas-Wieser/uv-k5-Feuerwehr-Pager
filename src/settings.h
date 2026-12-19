#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

// EEPROM map (24C64, 8 KiB, written in 8-byte pages)
//
//   0x0000 - 0x1CFF  CHIRP channel codeplug
//   0x1D00 - 0x1D0F  Settings_t (this file)
//   0x1D10 - 0x1DFF  Pager settings
//   0x1E00 - 0x1FFF  factory calibration - never written by this firmware
//
// CHIRP uploads 0x0000-0x1CFF and 0x1D10-0x1DFF (console.c skips 0x1D00-0x1D0F).

#define SETTINGS_EEPROM_ADDR 0x1D00
#define SETTINGS_MAGIC       0x314D354Bu  // "K5M1"

typedef enum {
    MOD_FM = 0,
    MOD_AM,
    MOD_USB,
    MOD_COUNT
} Modulation_t;

typedef struct {
    uint32_t magic;
    uint32_t frequency;   // 10 Hz units
    uint8_t  modulation;  // Modulation_t
    uint8_t  bandwidth;   // BK4819_FilterBandwidth_t
    uint8_t  dual_watch;  // raw value, see SETTINGS_GetDualWatch(); formerly an unused step index (0..8)
    uint8_t  squelch;     // 0 (open) .. 9
    uint8_t  backlight;   // 0..255
    uint8_t  channel_number; // selected CHIRP memory, 1..200
    uint8_t  tx_pin[2];   // transmit PIN, four BCD digits (0x00 0x00 = "0000")
} Settings_t;

_Static_assert(sizeof(Settings_t) == 16, "Settings_t must be two EEPROM pages");

extern Settings_t gSettings;

void SETTINGS_Load(void);
void SETTINGS_Save(void);

// Second channel for dual watch (radio.c): 0 = off, else channel number 1..200. Stored as
// 8 + number in Settings_t.dual_watch; the old step index values 0..8 and an erased 0xFF
// mean off.
uint8_t SETTINGS_GetDualWatch(void);
void    SETTINGS_SetDualWatch(uint8_t channel_number);

// Transmit PIN (default 0000). Digits are 0-9.
void SETTINGS_GetTxPin(uint8_t digits[4]);
void SETTINGS_SetTxPin(const uint8_t digits[4]);
bool SETTINGS_CheckTxPin(const uint8_t digits[4]);

#endif

#include <string.h>

#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "channel.h"
#include "radio.h"
#include "settings.h"

Settings_t gSettings;

static void Defaults(void)
{
    memset(&gSettings, 0, sizeof(gSettings));
    gSettings.magic      = SETTINGS_MAGIC;
    gSettings.frequency  = 44600625;  // 446.00625 MHz
    gSettings.modulation = MOD_FM;
    gSettings.bandwidth  = BK4819_FILTER_BW_NARROW;
    gSettings.dual_watch = 0;
    gSettings.squelch    = 3;
    gSettings.backlight  = 160;
    gSettings.channel_number = 1;

    // Programmed channels are never modified; start on the first one if present.
    RadioChannel_t channel;
    uint8_t index;
    if (CHANNEL_FindNext(CHANNEL_COUNT - 1, 1, &index, &channel))
        CHANNEL_ApplyToSettings(index, &channel);
}

void SETTINGS_Load(void)
{
    EEPROM_ReadBuffer(SETTINGS_EEPROM_ADDR, &gSettings, sizeof(gSettings));

    if (gSettings.magic != SETTINGS_MAGIC
        || !RADIO_IsValidFrequency(gSettings.frequency)
        || gSettings.modulation >= MOD_COUNT
        || gSettings.bandwidth > BK4819_FILTER_BW_NARROWER
        || gSettings.squelch > 9
        || gSettings.channel_number == 0
        || gSettings.channel_number > 200)
    {
        Defaults();
        SETTINGS_Save();
    }
}

uint8_t SETTINGS_GetDualWatch(void)
{
    const uint8_t raw = gSettings.dual_watch;
    return (raw > 8 && raw <= 8 + CHANNEL_COUNT) ? (uint8_t)(raw - 8) : 0;
}

void SETTINGS_SetDualWatch(uint8_t channel_number)
{
    gSettings.dual_watch = channel_number >= 1 && channel_number <= CHANNEL_COUNT
        ? (uint8_t)(8 + channel_number) : 0;
    SETTINGS_Save();
}

void SETTINGS_GetTxPin(uint8_t digits[4])
{
    const uint8_t nibbles[4] = {
        gSettings.tx_pin[0] >> 4, gSettings.tx_pin[0] & 0x0F,
        gSettings.tx_pin[1] >> 4, gSettings.tx_pin[1] & 0x0F,
    };
    // anything that is not a decimal digit (erased EEPROM) counts as the default 0000
    const bool valid = nibbles[0] <= 9 && nibbles[1] <= 9 && nibbles[2] <= 9 && nibbles[3] <= 9;
    for (uint8_t i = 0; i < 4; i++)
        digits[i] = valid ? nibbles[i] : 0;
}

void SETTINGS_SetTxPin(const uint8_t digits[4])
{
    gSettings.tx_pin[0] = (uint8_t)((digits[0] << 4) | digits[1]);
    gSettings.tx_pin[1] = (uint8_t)((digits[2] << 4) | digits[3]);
    SETTINGS_Save();
}

bool SETTINGS_CheckTxPin(const uint8_t digits[4])
{
    uint8_t pin[4];
    SETTINGS_GetTxPin(pin);
    uint8_t diff = 0;
    for (uint8_t i = 0; i < 4; i++)
        diff |= (uint8_t)(pin[i] ^ digits[i]);
    return diff == 0;
}

void SETTINGS_Save(void)
{
    // EEPROM_WriteBuffer skips pages whose contents are unchanged.
    const uint8_t *p = (const uint8_t *)&gSettings;
    for (unsigned i = 0; i < sizeof(gSettings); i += 8)
        EEPROM_WriteBuffer(SETTINGS_EEPROM_ADDR + i, p + i);
}

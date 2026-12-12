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
    gSettings.step_index = RADIO_DEFAULT_STEP_INDEX;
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
        || gSettings.step_index >= RADIO_STEP_COUNT
        || gSettings.squelch > 9
        || gSettings.channel_number == 0
        || gSettings.channel_number > 200)
    {
        Defaults();
        SETTINGS_Save();
    }
}

void SETTINGS_Save(void)
{
    // EEPROM_WriteBuffer skips pages whose contents are unchanged.
    const uint8_t *p = (const uint8_t *)&gSettings;
    for (unsigned i = 0; i < sizeof(gSettings); i += 8)
        EEPROM_WriteBuffer(SETTINGS_EEPROM_ADDR + i, p + i);
}

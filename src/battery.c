// Battery voltage from the SARADC, scaled with the radio's factory calibration
// (EEPROM 0x1F40, 6 x uint16; entry 3 is the reading at 7.60 V), as upstream
// helper/battery.c: volts_10mV = raw * 760 / cal[3]. Averaged over 4 samples.

#include "battery.h"
#include "board.h"
#include "driver/eeprom.h"

#define CAL_ADDR      0x1F40
#define CAL_DEFAULT   1900     // used if the calibration looks unprogrammed
#define SAMPLES       4

static uint16_t sCal760;       // ADC reading that corresponds to 7.60 V
static uint16_t sSamples[SAMPLES];
static uint16_t sCurrent[SAMPLES];
static uint8_t  sNext;

// Charging current reading above which the stock firmware reports "charging with Type-C"
#define CHARGING_CURRENT_RAW  500

void BATTERY_Init(void)
{
    uint16_t cal[6];
    EEPROM_ReadBuffer(CAL_ADDR, cal, sizeof cal);
    sCal760 = (cal[3] >= 1000 && cal[3] < 5000) ? cal[3] : CAL_DEFAULT;

    uint16_t current = 0;
    const uint16_t raw = BOARD_ReadBatteryRaw(&current);
    for (uint8_t i = 0; i < SAMPLES; i++) {
        sSamples[i] = raw;
        sCurrent[i] = current;
    }
}

void BATTERY_Sample(void)
{
    sSamples[sNext] = BOARD_ReadBatteryRaw(&sCurrent[sNext]);
    sNext = (sNext + 1) % SAMPLES;
}

uint16_t BATTERY_Get10mV(void)
{
    uint32_t sum = 0;
    for (uint8_t i = 0; i < SAMPLES; i++)
        sum += sSamples[i];
    return (uint16_t)((sum / SAMPLES) * 760u / sCal760);
}

uint16_t BATTERY_GetCurrentRaw(void)
{
    uint32_t sum = 0;
    for (uint8_t i = 0; i < SAMPLES; i++)
        sum += sCurrent[i];
    return (uint16_t)(sum / SAMPLES);
}

bool BATTERY_IsCharging(void)
{
    return BATTERY_GetCurrentRaw() > CHARGING_CURRENT_RAW;
}

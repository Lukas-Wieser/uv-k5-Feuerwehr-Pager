#include "bsp/dp32g030/gpio.h"
#include "driver/bk1080.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/system.h"

#define REG_POWER    0x02
#define REG_CHANNEL  0x03
#define REG_SYSCONF2 0x05
#define REG_STATUS_A 0x07   // bits 15..4 frequency error, 3..0 SNR
#define REG_STATUS_B 0x0A   // bit 12 AFC railed, 7..0 RSSI
#define REG_INTERNAL 0x19

static const uint16_t sInitTable[34] = {
    0x0008, 0x1080, 0x0201, 0x0000, 0x40C0, 0x0A1F, 0x002E, 0x02FF,
    0x5B11, 0x0000, 0x411E, 0x0000, 0xCE00, 0x0000, 0x0000, 0x1000,
    0x3197, 0x0000, 0x13FF, 0x9852, 0x0000, 0x0000, 0x0008, 0x0000,
    0x51E1, 0xA8BC, 0x2645, 0x00E4, 0x1CD8, 0x3A50, 0xEAE0, 0x3000,
    0x0200, 0x0000,
};

static bool sInitialised;

static uint16_t ReadRegister(uint8_t reg)
{
    uint8_t value[2];
    I2C_Start();
    I2C_Write(0x80);
    I2C_Write((uint8_t)((reg << 1) | I2C_READ));
    I2C_ReadBuffer(value, sizeof(value));
    I2C_Stop();
    return (uint16_t)((value[0] << 8) | value[1]);
}

static void WriteRegister(uint8_t reg, uint16_t value)
{
    const uint8_t data[2] = { (uint8_t)(value >> 8), (uint8_t)value };
    I2C_Start();
    I2C_Write(0x80);
    I2C_Write((uint8_t)((reg << 1) | I2C_WRITE));
    I2C_WriteBuffer(data, sizeof(data));
    I2C_Stop();
}

void BK1080_PowerDown(void)
{
    WriteRegister(REG_POWER, 0x0241);
    GPIO_SetBit(&GPIOB->DATA, GPIOB_PIN_BK1080);
}

void BK1080_PowerUp(uint16_t frequency)
{
    GPIO_ClearBit(&GPIOB->DATA, GPIOB_PIN_BK1080);

    if (!sInitialised) {
        for (uint8_t i = 0; i < sizeof(sInitTable) / sizeof(sInitTable[0]); i++)
            WriteRegister(i, sInitTable[i]);
        SYSTEM_DelayMs(250);
        WriteRegister(REG_INTERNAL, 0xA83C);
        WriteRegister(REG_INTERNAL, 0xA8BC);
        SYSTEM_DelayMs(60);
        sInitialised = true;
    } else {
        WriteRegister(REG_POWER, 0x0201);
    }
    WriteRegister(REG_SYSCONF2, 0x0A1F);
    BK1080_SetFrequency(frequency);
}

void BK1080_SetFrequency(uint16_t frequency)
{
    if (frequency < BK1080_FREQ_MIN)
        frequency = BK1080_FREQ_MIN;
    if (frequency > BK1080_FREQ_MAX)
        frequency = BK1080_FREQ_MAX;
    const uint16_t channel = (uint16_t)(frequency - BK1080_FREQ_MIN);   // band 0, 100 kHz raster

    // band bits 7..6 = 0 (87.5 - 108 MHz)
    WriteRegister(REG_SYSCONF2, (uint16_t)(ReadRegister(REG_SYSCONF2) & ~(3u << 6)));
    WriteRegister(REG_CHANNEL, channel);
    SYSTEM_DelayMs(10);
    WriteRegister(REG_CHANNEL, (uint16_t)(channel | 0x8000));   // tune
}

void BK1080_Mute(bool mute)
{
    WriteRegister(REG_POWER, mute ? 0x4201 : 0x0201);
}

void BK1080_ReadStatus(BK1080_Status_t *status)
{
    const uint16_t a = ReadRegister(REG_STATUS_A);
    const uint16_t b = ReadRegister(REG_STATUS_B);
    status->snr = (uint8_t)(a & 0x0F);
    status->rssi = (uint8_t)(b & 0xFF);
    status->afc_railed = (b & (1u << 12)) != 0;
    int16_t deviation = (int16_t)(a >> 4);   // 12 bit, two's complement
    if (deviation & 0x800)
        deviation = (int16_t)(deviation - 0x1000);
    status->deviation = deviation;
}

bool BK1080_IsStation(const BK1080_Status_t *status)
{
    return status->snr > 2 && !status->afc_railed && status->rssi >= 10
        && status->deviation > -280 && status->deviation < 280;
}

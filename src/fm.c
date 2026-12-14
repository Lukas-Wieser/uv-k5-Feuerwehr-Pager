// FM broadcast radio on the BK1080: manual frequency, stations in the EEPROM, seek.
//
// EEPROM layout like the stock firmware, so stations of the original firmware carry over:
//   0x0E40  20 x uint16 station frequency (100 kHz units, anything outside 875..1080 = empty)
//   0x0E88  uint16 last frequency, followed by bytes the stock firmware uses for other things

#include <string.h>

#include "alarm.h"
#include "driver/bk1080.h"
#include "driver/eeprom.h"
#include "driver/st7565.h"
#include "fm.h"
#include "gfx.h"
#include "radio.h"

#define STATION_BASE     0x0E40
#define LAST_FREQ_ADDR   0x0E88
#define SEEK_SETTLE_TICKS 7      // 70 ms until the chip has a usable reading

static bool     sActive;
static uint16_t sFrequency = 1000;
static uint16_t sStation[FM_STATION_COUNT];
static char     sEntry[5];
static uint8_t  sEntryLen;
static int8_t   sSeekDir;          // 0 = off, +1 / -1
static int8_t   sSeekPref = 1;     // direction of the next seek: set by the last UP / DOWN key
static uint8_t  sSeekTicks;
static uint16_t sSeekSteps;
static bool     sStarArmed, sMenuArmed, sFArmed;
static BK1080_Status_t sStatus;
static uint8_t  sStatusTicks;
static bool     sMuted;

static bool ValidFrequency(uint16_t f)
{
    return f >= BK1080_FREQ_MIN && f <= BK1080_FREQ_MAX;
}

static void SaveStations(void)
{
    const uint8_t *raw = (const uint8_t *)sStation;
    for (uint8_t i = 0; i < sizeof(sStation); i += 8)
        EEPROM_WriteBuffer((uint16_t)(STATION_BASE + i), raw + i);
}

static void SaveLastFrequency(void)
{
    uint8_t block[8];
    EEPROM_ReadBuffer(LAST_FREQ_ADDR, block, sizeof(block));
    block[0] = (uint8_t)sFrequency;
    block[1] = (uint8_t)(sFrequency >> 8);
    EEPROM_WriteBuffer(LAST_FREQ_ADDR, block);
}

static void SetMuted(bool mute)
{
    if (mute == sMuted)
        return;
    sMuted = mute;
    BK1080_Mute(mute);
    RADIO_SetFmAmp(!mute);
}

static int8_t FindStation(uint16_t f)
{
    for (uint8_t i = 0; i < FM_STATION_COUNT; i++)
        if (sStation[i] == f)
            return (int8_t)i;
    return -1;
}

static void Tune(uint16_t f)
{
    sFrequency = f;
    BK1080_SetFrequency(f);
}

static void Step(int8_t direction)
{
    uint16_t f = sFrequency;
    if (direction > 0)
        f = f >= BK1080_FREQ_MAX ? BK1080_FREQ_MIN : (uint16_t)(f + 1);
    else
        f = f <= BK1080_FREQ_MIN ? BK1080_FREQ_MAX : (uint16_t)(f - 1);
    Tune(f);
}

static void StartSeek(int8_t direction)
{
    sSeekDir = direction;
    sSeekSteps = 0;
    SetMuted(true);
    Step(direction);
    sSeekTicks = SEEK_SETTLE_TICKS;
}

static void StopSeek(void)
{
    sSeekDir = 0;
    SetMuted(false);
    SaveLastFrequency();
}

void FM_Init(void)
{
    EEPROM_ReadBuffer(STATION_BASE, sStation, sizeof(sStation));
    for (uint8_t i = 0; i < FM_STATION_COUNT; i++)
        if (!ValidFrequency(sStation[i]))
            sStation[i] = 0;

    uint16_t last = 0;
    EEPROM_ReadBuffer(LAST_FREQ_ADDR, &last, sizeof(last));
    if (ValidFrequency(last))
        sFrequency = last;

    BK1080_PowerDown();
}

bool FM_IsActive(void)
{
    return sActive;
}

void FM_Start(void)
{
    if (sActive)
        return;
    sActive = true;
    sEntryLen = 0;
    sSeekDir = 0;
    sStarArmed = sMenuArmed = sFArmed = false;
    sMuted = false;
    RADIO_SetFm(true);
    BK1080_PowerUp(sFrequency);
    RADIO_SetFmAmp(true);
}

void FM_Stop(void)
{
    if (!sActive)
        return;
    sActive = false;
    sSeekDir = 0;
    RADIO_SetFmAmp(false);
    BK1080_PowerDown();
    RADIO_SetFm(false);
}

void FM_ClearArmed(void)
{
    sStarArmed = sMenuArmed = sFArmed = false;
}

void FM_Tick10ms(void)
{
    if (!sActive)
        return;

    // An alarm always wins: the radio goes off and the pager takes over
    if (ALARM_IsRunning()) {
        FM_Stop();
        return;
    }

    if (sSeekDir != 0) {
        if (sSeekTicks > 0) {
            sSeekTicks--;
            return;
        }
        BK1080_ReadStatus(&sStatus);
        if (BK1080_IsStation(&sStatus)) {
            StopSeek();
            return;
        }
        if (++sSeekSteps > BK1080_FREQ_MAX - BK1080_FREQ_MIN) {
            StopSeek();   // full circle without a station
            return;
        }
        Step(sSeekDir);
        sSeekTicks = SEEK_SETTLE_TICKS;
        return;
    }

    if (++sStatusTicks >= 25) {   // signal bar, four times a second
        sStatusTicks = 0;
        BK1080_ReadStatus(&sStatus);
    }
}

static void ToggleStation(void)
{
    const int8_t index = FindStation(sFrequency);
    if (index >= 0) {
        sStation[index] = 0;
    } else {
        uint8_t free_slot = FM_STATION_COUNT;
        for (uint8_t i = 0; i < FM_STATION_COUNT; i++) {
            if (sStation[i] == 0) {
                free_slot = i;
                break;
            }
        }
        if (free_slot == FM_STATION_COUNT)
            return;   // list full
        sStation[free_slot] = sFrequency;
    }
    SaveStations();
}

// Next stored frequency above the current one, wrapping around
static void NextStation(void)
{
    uint16_t best = 0, lowest = 0;
    for (uint8_t i = 0; i < FM_STATION_COUNT; i++) {
        const uint16_t f = sStation[i];
        if (f == 0)
            continue;
        if (lowest == 0 || f < lowest)
            lowest = f;
        if (f > sFrequency && (best == 0 || f < best))
            best = f;
    }
    if (best == 0)
        best = lowest;
    if (best != 0) {
        Tune(best);
        SaveLastFrequency();
    }
}

static void EntryKey(uint8_t digit)
{
    if (sEntryLen < 4)
        sEntry[sEntryLen++] = (char)('0' + digit);
    // 3 digits (e.g. 899 = 89.9) when it starts with 8 or 9, else 4 digits (1000-1080)
    const bool complete = (sEntry[0] != '1' && sEntryLen == 3) || sEntryLen == 4;
    if (!complete)
        return;
    uint16_t f = 0;
    for (uint8_t i = 0; i < sEntryLen; i++)
        f = (uint16_t)(f * 10 + (uint8_t)(sEntry[i] - '0'));
    sEntryLen = 0;
    if (ValidFrequency(f)) {
        Tune(f);
        SaveLastFrequency();
    }
}

bool FM_HandleKey(KeyEvent_t ev)
{
    if (!sActive)
        return false;
    const uint8_t k = (uint8_t)ev.key;

    // PTT (monitor, transmit) is not available while the radio plays
    if (ev.key == KEY_PTT)
        return true;

    // any other key stops a running seek
    if (sSeekDir != 0 && ev.type == KEV_PRESS) {
        StopSeek();
        return true;
    }

    switch (ev.key) {
    case KEY_EXIT:
        if (ev.type == KEV_PRESS) {
            if (sEntryLen > 0)
                sEntryLen = 0;
            else
                FM_Stop();
        }
        return true;

    case KEY_UP:
    case KEY_DOWN:
        if (ev.type == KEV_PRESS || ev.type == KEV_REPEAT) {
            sEntryLen = 0;
            sSeekPref = ev.key == KEY_UP ? 1 : -1;   // the next seek runs in this direction
            Step(sSeekPref);
            if (ev.type == KEV_PRESS)
                SaveLastFrequency();
        }
        return true;

    case KEY_STAR:   // seek in the direction of the last UP / DOWN key
        if (ev.type == KEV_PRESS)
            StartSeek(sSeekPref);
        return true;

    case KEY_F:      // short: next stored station (long press locks the keys, handled elsewhere)
        if (ev.type == KEV_PRESS)
            sFArmed = true;
        else if (ev.type == KEV_RELEASE && sFArmed) {
            sFArmed = false;
            NextStation();
        }
        return true;

    case KEY_MENU:   // short: store or delete the station, long: settings menu
        if (ev.type == KEV_PRESS) {
            sMenuArmed = true;
            return true;
        }
        if (ev.type == KEV_LONG) {
            sMenuArmed = false;
            return false;
        }
        if (ev.type == KEV_RELEASE && sMenuArmed) {
            sMenuArmed = false;
            ToggleStation();
        }
        return true;

    default:
        break;
    }

    if (k <= 9 && ev.type == KEV_PRESS) {
        EntryKey(k);
        return true;
    }
    return true;
}

static void AppendDigit(char *out, uint8_t *n, uint8_t d)
{
    out[(*n)++] = (char)('0' + d);
}

static void FormatFrequency(uint16_t f, char *out)
{
    uint8_t n = 0;
    if (f >= 1000)
        AppendDigit(out, &n, (uint8_t)(f / 1000));
    AppendDigit(out, &n, (uint8_t)((f / 100) % 10));
    AppendDigit(out, &n, (uint8_t)((f / 10) % 10));
    out[n++] = '.';
    AppendDigit(out, &n, (uint8_t)(f % 10));
    out[n] = '\0';
}

void FM_Draw(void)
{
    GFX_Clear();
    GFX_Text(0, 0, "FM RADIO");
    const int8_t index = FindStation(sFrequency);
    GFX_HLine(0, LCD_WIDTH - 1, 9);

    char text[8];
    uint8_t n = 0;
    if (sEntryLen > 0) {
        for (uint8_t i = 0; i < sEntryLen; i++)
            text[n++] = sEntry[i];
        text[n++] = '-';
        text[n] = '\0';
    } else {
        FormatFrequency(sFrequency, text);
    }
    GFX_BigText(10, 2, text);
    GFX_Text(94, 3, "MHz");

    // stored or not
    if (index >= 0) {
        char slot[24] = "STORED M";
        uint8_t m = 8;
        AppendDigit(slot, &m, (uint8_t)((index + 1) / 10));
        AppendDigit(slot, &m, (uint8_t)((index + 1) % 10));
        slot[m] = '\0';
        GFX_Text(0, 4, slot);
        GFX_TextRight(LCD_WIDTH, 4, "MENU=Del");
    } else {
        GFX_Text(0, 4, "not stored");
        GFX_TextRight(LCD_WIDTH, 4, "MENU=Save");
    }

    if (sSeekDir != 0) {
        GFX_Text(0, 5, "Seeking...");
    } else {
        // signal strength bar
        const uint8_t level = sStatus.rssi > 60 ? 60 : sStatus.rssi;
        const uint8_t width = (uint8_t)(level * 100 / 60);
        GFX_Text(0, 5, "RSSI");
        GFX_HLine(30, 30 + width, 41);
        GFX_HLine(30, 30 + width, 42);
        GFX_HLine(30, 30 + width, 43);
    }
    GFX_Text(0, 6, sSeekPref > 0 ? "*=Seek UP  #=Next" : "*=Seek DN  #=Next");
    GFX_Text(0, 7, "EXIT=Off");
}

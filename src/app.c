// Single-VFO receiver UI.
//
// Keys
//   0-9          type a frequency. The first three digits are MHz
//                (1 4 5 5 = 145.5 MHz); press * to place the decimal point
//                yourself (1 2 9 6 * 5 = 1296.5 MHz, 2 7 * 1 8 5 = 27.185 MHz).
//                Entry completes after 5 decimal digits or on MENU.
//   MENU         confirm typed frequency / otherwise cycle tuning step
//   EXIT         delete last typed character (hold: cancel entry)
//   UP / DOWN    tune by one step (hold to repeat)
//   *            while typing: decimal point; otherwise cycle FM -> AM -> USB
//   F (#)        cycle filter bandwidth 25k -> 12.5k -> 6.25k
//   SIDE1/SIDE2  squelch down / up (0 = open)
//   PTT          monitor (opens squelch while held) - this firmware never transmits

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "app.h"
#include "alarm.h"
#include "battery.h"
#include "board.h"
#include "console.h"
#include "driver/bk4819.h"
#include "driver/st7565.h"
#include "gfx.h"
#include "icons.h"
#include "input.h"
#include "menu_pager.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"
#include "zvei.h"

#define ENTRY_MAX           10    // "MMMM.KKKHH" -> 10 Hz resolution
#define FRAC_DIGITS         5     // decimal digits of MHz in 10 Hz units
#define BACKLIGHT_TICKS     1000  // 10 s
#define SAVE_DELAY_TICKS    300   // write EEPROM 3 s after the last change
#define RSSI_TICKS          10    // 100 ms
#define MESSAGE_TICKS       150   // 1.5 s
#define BATTERY_TICKS       50    // sample every 500 ms

static char     sEntry[ENTRY_MAX + 1];
static uint8_t  sEntryLen;
static uint16_t sBacklightTicks;
static uint16_t sSaveTicks;      // 0 = nothing pending
static uint8_t  sRssiTicks;
static int16_t  sRssi_dBm = -160;
static const char *sMessage;
static uint8_t  sMessageTicks;
static bool     sDirty = true;

// Pager mode state
static bool sPagerMenuActive = false;

static const char *const BW_NAMES[] = { "25k", "12.5k", "6.25k" };

// ---------------------------------------------------------------- helpers

static void U32ToDec(uint32_t v, char *out, uint8_t width)  // zero-padded
{
    for (int i = width - 1; i >= 0; i--) {
        out[i] = '0' + (v % 10);
        v /= 10;
    }
    out[width] = '\0';
}

static void FormatStep(uint16_t step, char *out)  // 10 Hz units -> "12.5k"
{
    const uint32_t hz = (uint32_t)step * 10;
    const uint32_t k  = hz / 1000;
    const uint32_t frac = hz % 1000;  // Hz part
    char *p = out;
    char tmp[8];
    U32ToDec(k, tmp, k >= 100 ? 3 : (k >= 10 ? 2 : 1));
    for (char *t = tmp; *t; t++) *p++ = *t;
    if (frac) {
        *p++ = '.';
        U32ToDec(frac, tmp, 3);
        // trim trailing zeros
        int n = 3;
        while (n > 1 && tmp[n - 1] == '0') n--;
        for (int i = 0; i < n; i++) *p++ = tmp[i];
    }
    *p++ = 'k';
    *p = '\0';
}

static void ShowMessage(const char *msg)
{
    sMessage      = msg;
    sMessageTicks = MESSAGE_TICKS;
    sDirty        = true;
}

static void SettingsChanged(bool retune)
{
    if (retune)
        RADIO_Apply();
    sSaveTicks = SAVE_DELAY_TICKS;
    sDirty     = true;
}

static void WakeBacklight(void)
{
    BOARD_SetBacklight(gSettings.backlight);
    sBacklightTicks = BACKLIGHT_TICKS;
}

// ---------------------------------------------------------------- actions

static void SetFrequency(uint32_t f)
{
    if (!RADIO_IsValidFrequency(f)) {
        ShowMessage("OUT OF RANGE");
        return;
    }
    gSettings.frequency = f;
    SettingsChanged(true);
}

static void Tune(int dir)
{
    const uint32_t step = RADIO_STEP_TABLE[gSettings.step_index];
    uint32_t f = gSettings.frequency;

    // snap to the step grid first, then move
    const uint32_t rem = f % step;
    if (rem)
        f = dir > 0 ? f - rem + step : f - rem;
    else
        f = dir > 0 ? f + step : f - step;

    // skip over the chip's dead zone
    if (!RADIO_IsValidFrequency(f)) {
        if (dir > 0 && f < 84000000u && f >= 63000000u)
            f = 84000000u;
        else if (dir < 0 && f < 84000000u && f >= 63000000u)
            f = 63000000u - step;
    }
    SetFrequency(f);
}

// Splits the entry into MHz and fraction parts. Without an explicit '.',
// the first three digits are MHz.
static void SplitEntry(const char **mhz, uint8_t *mhz_len, const char **frac, uint8_t *frac_len)
{
    const char *dot = memchr(sEntry, '.', sEntryLen);
    if (dot) {
        *mhz_len = (uint8_t)(dot - sEntry);
        *frac    = dot + 1;
    } else {
        *mhz_len = sEntryLen < 3 ? sEntryLen : 3;
        *frac    = sEntry + *mhz_len;
    }
    *mhz      = sEntry;
    *frac_len = (uint8_t)(sEntry + sEntryLen - *frac);
}

static void ClearEntry(void)
{
    sEntryLen = 0;
    sEntry[0] = '\0';
    sDirty    = true;
}

static void CommitEntry(void)
{
    if (sEntryLen == 0)
        return;

    const char *mhz, *frac;
    uint8_t mhz_len, frac_len;
    SplitEntry(&mhz, &mhz_len, &frac, &frac_len);

    uint32_t f = 0;
    for (uint8_t i = 0; i < mhz_len; i++)
        f = f * 10 + (uint32_t)(mhz[i] - '0');
    for (uint8_t i = 0; i < FRAC_DIGITS; i++)
        f = f * 10 + (i < frac_len ? (uint32_t)(frac[i] - '0') : 0);

    ClearEntry();
    SetFrequency(f);
}

static void EntryAppend(char c)
{
    if (sEntryLen >= ENTRY_MAX)
        return;

    const bool has_dot = memchr(sEntry, '.', sEntryLen) != NULL;
    if (c == '.' && (has_dot || sEntryLen == 0 || sEntryLen > 4))
        return;

    sEntry[sEntryLen++] = c;
    sEntry[sEntryLen]   = '\0';
    sDirty = true;

    const char *mhz, *frac;
    uint8_t mhz_len, frac_len;
    SplitEntry(&mhz, &mhz_len, &frac, &frac_len);
    if (frac_len >= FRAC_DIGITS)
        CommitEntry();
}

static void HandleKey(KeyEvent_t ev)
{
    const KEY_Code_t k = ev.key;

    // If pager menu is active, let it handle the key
    if (sPagerMenuActive) {
        if (MENU_PAGER_HandleKey(k)) {
            if (!MENU_PAGER_IsActive()) {
                sPagerMenuActive = false;
            }
            sDirty = true;
            return;
        }
    }

    if (k == KEY_PTT) {
        if (ev.type == KEV_PRESS) {
            // In pager mode, PTT acknowledges alarm
            if (gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_GetState() != ALARM_STATE_IDLE) {
                ALARM_Acknowledge();
            } else {
                RADIO_SetMonitor(true);
            }
        }
        if (ev.type == KEV_RELEASE) RADIO_SetMonitor(false);
        sDirty = true;
        return;
    }

    const bool press  = ev.type == KEV_PRESS;
    const bool repeat = ev.type == KEV_LONG || ev.type == KEV_REPEAT;
    if (!press && !repeat)
        return;

    if (k <= KEY_9) {
        if (press) {
            EntryAppend('0' + (k - KEY_0));
        }
        return;
    }

    switch (k) {
    case KEY_MENU:
        if (!press) break;
        // Long press to open pager menu (if pager mode enabled)
        if (ev.type == KEV_LONG && gSettingsPager.mode != PAGER_MODE_DISABLED) {
            sPagerMenuActive = true;
            MENU_PAGER_Init();
            break;
        }
        if (sEntryLen) {
            CommitEntry();
        } else {
            gSettings.step_index = (gSettings.step_index + 1) % RADIO_STEP_COUNT;
            SettingsChanged(false);
        }
        break;

    case KEY_EXIT:
        if (sEntryLen) {
            if (repeat) {
                ClearEntry();
            } else {
                sEntry[--sEntryLen] = '\0';
                sDirty = true;
            }
        }
        break;

    case KEY_UP:
    case KEY_DOWN:
        if (sEntryLen) break;
        Tune(k == KEY_UP ? +1 : -1);
        break;

    case KEY_STAR:
        if (!press) break;
        if (sEntryLen) {
            EntryAppend('.');
            break;
        }
        gSettings.modulation = (gSettings.modulation + 1) % MOD_COUNT;
        SettingsChanged(true);
        break;

    case KEY_F:
        if (!press) break;
        gSettings.bandwidth = (gSettings.bandwidth + 1) % 3;
        SettingsChanged(true);
        break;

    case KEY_SIDE1:
        if (gSettings.squelch > 0) {
            gSettings.squelch--;
            SettingsChanged(true);
        }
        break;

    case KEY_SIDE2:
        if (gSettings.squelch < 9) {
            gSettings.squelch++;
            SettingsChanged(true);
        }
        break;

    default:
        break;
    }
}

// ---------------------------------------------------------------- drawing

// "7.84V"
static void FormatVolts(uint16_t v10mV, char *out)
{
    U32ToDec(v10mV / 100, out, v10mV >= 1000 ? 2 : 1);
    char *p = out + strlen(out);
    *p++ = '.';
    U32ToDec(v10mV % 100, p, 2);
    strcat(out, "V");
}

static void DrawStatusLine(void)
{
    char buf[24];
    // modulation icon (FM/AM/USB waveform), then filter bandwidth
    memcpy(&gFrameBuffer[0][0], ICON_MODULATION[gSettings.modulation], ICON_W);
    GFX_Text(ICON_W + 4, 0, BW_NAMES[gSettings.bandwidth]);

    // right side: "7.84V SQ3"
    FormatVolts(BATTERY_Get10mV(), buf);
    strcat(buf, " SQ");
    const size_t n = strlen(buf);
    buf[n] = '0' + gSettings.squelch;
    buf[n + 1] = '\0';
    GFX_TextRight(LCD_WIDTH, 0, buf);
    GFX_HLine(0, LCD_WIDTH - 1, 9);
}

static void DrawFrequency(void)
{
    char big[ENTRY_MAX + 2];
    char small[3] = { 0 };
    uint8_t n = 0;

    if (sEntryLen) {
        // what has been typed so far, with the implied point, and a '-' cursor
        const char *mhz, *frac;
        uint8_t mhz_len, frac_len;
        SplitEntry(&mhz, &mhz_len, &frac, &frac_len);
        memcpy(big + n, mhz, mhz_len);
        n += mhz_len;
        if (frac_len || memchr(sEntry, '.', sEntryLen))
            big[n++] = '.';
        memcpy(big + n, frac, frac_len);
        n += frac_len;
        big[n++] = '-';
        big[n] = '\0';
        GFX_Text(0, 4, "MENU=OK EXIT=DEL");
    } else {
        // MHz without leading zeros, then 3 decimals big and 2 decimals small
        const uint32_t f = gSettings.frequency;
        char frac[FRAC_DIGITS + 1];
        char mhz[6];
        const uint32_t m = f / 100000;
        U32ToDec(m, mhz, m >= 1000 ? 4 : (m >= 100 ? 3 : (m >= 10 ? 2 : 1)));
        U32ToDec(f % 100000, frac, FRAC_DIGITS);
        for (char *p = mhz; *p; p++) big[n++] = *p;
        big[n++] = '.';
        memcpy(big + n, frac, 3);
        n += 3;
        big[n] = '\0';
        small[0] = frac[3];
        small[1] = frac[4];
    }

    // width: digits * 12 + 4 for the point, + 14 for the small digits
    uint8_t width = 0;
    for (const char *p = big; *p; p++)
        width += (*p == '.') ? 4 : (GFX_BIG_W + 2);
    if (small[0])
        width += 14;
    uint8_t x = width < LCD_WIDTH ? (LCD_WIDTH - width) / 2 : 0;
    x = GFX_BigDigits(x, 2, big);
    if (small[0])
        GFX_Text(x + 1, 3, small);
}

static void DrawInfo(void)
{
    char buf[16];
    FormatStep(RADIO_STEP_TABLE[gSettings.step_index], buf);
    uint8_t x = GFX_Text(0, 5, "STEP ");
    GFX_Text(x, 5, buf);

    if (RADIO_IsMonitoring())
        GFX_TextRight(LCD_WIDTH, 5, "MON");
    else if (RADIO_IsAudioOpen())
        GFX_TextRight(LCD_WIDTH, 5, "RX");
}

static void DrawRssi(void)
{
    // dBm text
    char buf[10];
    int16_t v = sRssi_dBm;
    char *p = buf;
    if (v < 0) { *p++ = '-'; v = -v; }
    U32ToDec((uint32_t)v, p, v >= 100 ? 3 : (v >= 10 ? 2 : 1));
    strcat(buf, "dBm");
    GFX_TextRight(LCD_WIDTH, 7, buf);

    // bar: -130 dBm .. -50 dBm across 0..84 px on page 7
    const int16_t lo = -130, hi = -50;
    int16_t clamped = sRssi_dBm < lo ? lo : (sRssi_dBm > hi ? hi : sRssi_dBm);
    const uint8_t len = (uint8_t)((clamped - lo) * 84 / (hi - lo));
    for (uint8_t i = 0; i < 84; i++)
        gFrameBuffer[7][i] = (i < len) ? ((i % 3 == 2) ? 0x00 : 0x7E) : ((i % 6 == 0) ? 0x40 : 0x00);
}

static void Render(void)
{
    if (sPagerMenuActive) {
        MENU_PAGER_Draw();
        ST7565_Blit();
        return;
    }

    // Show alarm status if pager mode is active and alarm active
    if (gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_GetState() != ALARM_STATE_IDLE) {
        GFX_Clear();
        GFX_Text(0, 0, "*** ALARM ***");
        char buf[16];
        const char *alarm_names[] = {"T440", "T880", "WOOP", "WAIL"};
        if (ALARM_GetCurrentType() < 4) {
            strcpy(buf, alarm_names[ALARM_GetCurrentType()]);
        } else {
            strcpy(buf, "???");
        }
        GFX_Text(0, 1, buf);
        GFX_Text(0, 2, "PTT to ACK");
        ST7565_Blit();
        return;
    }

    GFX_Clear();
    DrawStatusLine();
    DrawFrequency();
    DrawInfo();
    DrawRssi();

    if (sMessage) {
        const uint8_t w = GFX_TextWidth(sMessage);
        const uint8_t x = (LCD_WIDTH - w) / 2;
        memset(gFrameBuffer[4], 0, LCD_WIDTH);
        GFX_Text(x, 4, sMessage);
        GFX_InvertPage(4, x > 2 ? x - 2 : 0, x + w);
    }

    ST7565_Blit();
}

// ---------------------------------------------------------------- entry points

void APP_Redraw(void)
{
    sDirty = true;
}

void APP_Init(void)
{
    WakeBacklight();
    SETTINGS_PAGER_Load();
    ALARM_Init();
    ZVEI_Init();
    MENU_PAGER_Init();
    Render();
}

void APP_Tick10ms(void)
{
    const KeyEvent_t ev = INPUT_Poll10ms();
    if (ev.type != KEV_NONE) {
        if (ev.type == KEV_PRESS)
            WakeBacklight();
        HandleKey(ev);
    }

    CONSOLE_Poll();
    RADIO_Poll();

    // Pager mode: tick alarm and check for ZVEI codes
    if (gSettingsPager.mode != PAGER_MODE_DISABLED) {
        ALARM_Tick10ms();

        // Check if 5-tone has been detected and matches one of our codes
        if (ZVEI_GetState() == ZVEI_STATE_DETECTED) {
            ZVEI_Code_t detected_code;
            if (ZVEI_GetDetectedCode(&detected_code)) {
                // Check against enabled codes
                for (int i = 0; i < 2; i++) {
                    if (gSettingsPager.code_enabled[i] && ZVEI_MatchesCode(&gSettingsPager.target_code[i])) {
                        // Match found - trigger alarm
                        if (gSettingsPager.alarm_config[i].enabled) {
                            ALARM_Start((AlarmType_t)gSettingsPager.alarm_config[i].type);
                        }
                        break;
                    }
                }
            }
            ZVEI_Reset();
        }
    }

    if (++sRssiTicks >= RSSI_TICKS) {
        sRssiTicks = 0;
        const int16_t r = RADIO_GetRSSI_dBm();
        if (r != sRssi_dBm) {
            sRssi_dBm = r;
            sDirty = true;
        }
    }

    static uint8_t batteryTicks;
    if (++batteryTicks >= BATTERY_TICKS) {
        batteryTicks = 0;
        static uint16_t lastVolts;
        BATTERY_Sample();
        if (BATTERY_Get10mV() != lastVolts) {
            lastVolts = BATTERY_Get10mV();
            sDirty = true;
        }
    }

    static bool lastAudio;
    if (RADIO_IsAudioOpen() != lastAudio) {
        lastAudio = RADIO_IsAudioOpen();
        sDirty = true;
    }

    if (sMessageTicks && --sMessageTicks == 0) {
        sMessage = NULL;
        sDirty = true;
    }

    if (sBacklightTicks && --sBacklightTicks == 0)
        BOARD_SetBacklight(0);

    if (sSaveTicks && --sSaveTicks == 0)
        SETTINGS_Save();

    if (sDirty) {
        sDirty = false;
        Render();
    }
}

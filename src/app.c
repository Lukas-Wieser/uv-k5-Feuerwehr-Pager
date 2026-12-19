// Pager UI. Frequency and radio settings are locked; channel selection is
// available through the PIN-protected menu.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "app.h"
#include "alarm.h"
#include "audio.h"
#include "battery.h"
#include "fm.h"
#include "board.h"
#include "channel.h"
#include "console.h"
#include "driver/bk4819.h"
#include "driver/st7565.h"
#include "gfx.h"
#include "input.h"
#include "menu_pager.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"
#include "zvei.h"

#define FRAC_DIGITS         5     // decimal digits of MHz in 10 Hz units
#define RSSI_TICKS          10    // 100 ms
#define BATTERY_TICKS       50    // sample every 500 ms

// Low battery warning for the 2S Li-ion pack: the status line shows LOW BAT and a short
// beep repeats. Hysteresis keeps the warning from flickering when the voltage sags under
// load. The beep is kept short and only sounds while the channel is quiet, because the
// receiver is deaf while a tone plays.
#define LOW_BAT_ON_10MV     680   // 6.80 V = about 3.40 V per cell
#define LOW_BAT_OFF_10MV    700   // 7.00 V
#define LOW_BAT_BEEP_TICKS  30000 // every 5 minutes
#define LOW_BAT_BEEP_HZ     880
#define LOW_BAT_BEEP_MS     150
#define LOW_BAT_QUIET_DBM   (-100) // beep only below this RSSI (channel free)
static bool     sLowBattery;
static uint16_t sLowBatteryBeepTicks;

static char     sChanEntry[4];      // channel number typed on the home screen
static uint8_t  sChanLen;
static uint8_t  sChanTicks;        // countdown in 10 ms ticks until a short entry is applied
static char     sSquelchText[12];
static uint16_t sBacklightTicks;
static bool     sHomeFArmed;        // F pressed on the home screen, short press opens the FM radio
static bool     sBacklightAlways;   // display light never times out
static uint8_t  sRssiTicks;
static int16_t  sRssi_dBm = -160;
static bool     sDirty = true;

// Alarm blinking: backlight and inverted display toggle while an alarm is running
#define BLINK_TICKS         25    // 250 ms per phase
static uint8_t  sBlinkTicks;
static bool     sBlinking;
static bool     sBlinkOff;        // true in the dark/inverted phase

// Pager mode state
static bool sPagerMenuActive = false;
static bool sMenuShortArmed;   // MENU went down and no long press happened yet

// Key lock: a long press of F locks all keys including PTT, another one unlocks.
static bool sLocked;

// Transmit mode: hold * (long) and press PTT; after the transmit PIN PTT transmits instead of
// opening the monitor. The mode is never stored, so it is off again after a restart.
#define TX_STAR_WINDOW_TICKS 3     // PTT must follow the release of "*" within 30 ms
static bool    sTxMode;
static bool    sTxPinEntry;
static uint8_t sTxPinDigits[4];
static uint8_t sTxPinCount;
static bool    sStarLong;          // "*" held long, still down
static uint8_t sStarWindowTicks;   // "*" was released this moment (PTT takes over the key scan)
static bool    sLastTx;
static bool    sStarShortArmed;    // "*" went down and no long press happened yet

// Short message on the home screen
#define NOTICE_TICKS 200
static const char *sNotice;
static uint8_t     sNoticeTicks;

// Name of the current mode for the home screen
static const char *ModeLabel(void)
{
    switch (gSettingsPager.mode) {
    case PAGER_MODE_DISABLED:  return "Radio-Mode";
    case PAGER_MODE_LISTENING: return "Pager+Radio";
    default:                   return "Pager-Mode";
    }
}

static void ShowNotice(const char *text)
{
    sNotice = text;
    sNoticeTicks = NOTICE_TICKS;
    sDirty = true;
}

// Alarm screen list, newest alarm first: running/unacknowledged alarms, then the
// history of dismissed ones. A separator line sits between the two groups and wherever
// two neighbouring alarms are more than ALARM_GAP_S apart.
#define ALARM_ROWS_VISIBLE  3
#define ALARM_GAP_S         (15u * 60u)
static uint8_t sAlarmScroll;
static bool    sExitPending;     // EXIT pressed on the alarm screen: short = close, long = clear history
static bool    sClearConfirm;    // "Delete alarm history?" is shown

typedef enum { ROW_NONE, ROW_ENTRY, ROW_SEPARATOR } AlarmRowKind_t;

static bool AlarmGetEntry(uint8_t k, AlarmEntry_t *entry)
{
    const uint8_t events = ALARM_GetEventCount();
    return k < events
        ? ALARM_GetEvent(events - 1 - k, entry)
        : ALARM_GetHistory(k - events, entry);
}

static bool AlarmSeparatorBefore(uint8_t k)
{
    AlarmEntry_t newer, older;

    if (k == 0 || !AlarmGetEntry(k - 1, &newer) || !AlarmGetEntry(k, &older))
        return false;
    if (k == ALARM_GetEventCount())
        return true;
    // Entries read back after a power-up have no time: one group, apart from newer ones
    if (newer.restored || older.restored)
        return newer.restored != older.restored;
    const uint32_t gap = newer.time_s > older.time_s
        ? newer.time_s - older.time_s
        : older.time_s - newer.time_s;
    return gap > ALARM_GAP_S;
}

static uint8_t AlarmRowCount(void)
{
    const uint8_t entries = ALARM_GetEventCount() + ALARM_GetHistoryCount();
    uint8_t rows = entries;
    for (uint8_t k = 1; k < entries; k++) {
        if (AlarmSeparatorBefore(k))
            rows++;
    }
    return rows;
}

static AlarmRowKind_t AlarmGetRow(uint8_t row, AlarmEntry_t *entry)
{
    const uint8_t entries = ALARM_GetEventCount() + ALARM_GetHistoryCount();
    uint8_t r = 0;

    for (uint8_t k = 0; k < entries; k++) {
        if (AlarmSeparatorBefore(k)) {
            if (r == row)
                return ROW_SEPARATOR;
            r++;
        }
        if (r == row)
            return AlarmGetEntry(k, entry) ? ROW_ENTRY : ROW_NONE;
        r++;
    }
    return ROW_NONE;
}

static void ScrollAlarmScreen(bool down)
{
    const uint8_t rows = AlarmRowCount();
    const uint8_t max_scroll = rows > ALARM_ROWS_VISIBLE ? rows - ALARM_ROWS_VISIBLE : 0;

    if (down && sAlarmScroll < max_scroll)
        sAlarmScroll++;
    else if (!down && sAlarmScroll > 0)
        sAlarmScroll--;
}

// ---------------------------------------------------------------- helpers

static void AppendNumber(char *out, uint32_t v)   // not padded
{
    char digits[10];
    uint8_t n = 0;
    out += strlen(out);
    do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < sizeof(digits));
    while (n)
        *out++ = digits[--n];
    *out = '\0';
}

static void U32ToDec(uint32_t v, char *out, uint8_t width)  // zero-padded
{
    for (int i = width - 1; i >= 0; i--) {
        out[i] = '0' + (v % 10);
        v /= 10;
    }
    out[width] = '\0';
}

static bool DisplayLit(void)
{
    return sBacklightTicks > 0 || sBlinking;
}

// Unit of an age in seconds: "45s", "12m", "3h", "2d"
static void AppendAge(char *out, uint32_t seconds)
{
    char unit = 's';
    if (seconds >= 86400u) { seconds /= 86400u; unit = 'd'; }
    else if (seconds >= 3600u) { seconds /= 3600u; unit = 'h'; }
    else if (seconds >= 60u) { seconds /= 60u; unit = 'm'; }
    if (seconds > 99)
        seconds = 99;
    AppendNumber(out, seconds);
    const size_t n = strlen(out);
    out[n] = unit;
    out[n + 1] = '\0';
}

static void WakeBacklight(void)
{
    // Changes made while the backlight was off were not drawn: catch up now
    if (!DisplayLit())
        sDirty = true;
    BOARD_SetBacklight(gSettings.backlight);
    // 0 seconds = always on: the counter stays at 1 and never runs down
    const uint16_t seconds =
        SETTINGS_PAGER_BacklightSeconds(SETTINGS_PAGER_GetBacklightTime());
    sBacklightTicks = seconds ? (uint16_t)(seconds * 100u) : 1;
    sBacklightAlways = seconds == 0;
}

static void UpdateBlinking(void)
{
    const bool blinking = ALARM_IsRunning();

    if (blinking) {
        if (!sBlinking) {
            sBlinking = true;
            sBlinkOff = false;
            sBlinkTicks = 0;
            BOARD_SetBacklight(gSettings.backlight);
            sDirty = true;
        }
        if (++sBlinkTicks >= BLINK_TICKS) {
            sBlinkTicks = 0;
            sBlinkOff = !sBlinkOff;
            BOARD_SetBacklight(sBlinkOff ? 0 : gSettings.backlight);
            sDirty = true;
        }
    } else if (sBlinking) {
        sBlinking = false;
        sBlinkOff = false;
        WakeBacklight();
        sDirty = true;
    }
}

// A silenced alarm that nobody acknowledged flashes the red LED briefly every 2 s. The LED
// needs no audio, so the receiver keeps listening, and it costs next to no power.
#define REMINDER_PERIOD_TICKS 200
#define REMINDER_ON_TICKS     8
static uint8_t sReminderTicks;
static bool    sReminderLed;

static void UpdateReminder(void)
{
    if (RADIO_IsTransmitting())
        return;   // the red LED shows the transmission
    const bool pending = gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_HasPending();
    bool led = false;

    if (pending) {
        if (++sReminderTicks >= REMINDER_PERIOD_TICKS)
            sReminderTicks = 0;
        led = sReminderTicks < REMINDER_ON_TICKS;
    } else {
        sReminderTicks = 0;
    }

    if (led != sReminderLed) {
        sReminderLed = led;
        BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, led);
    }
}

static void UpdateLowBattery(void)
{
    // The voltage drops while the speaker plays, so only judge it without sound
    if (!AUDIO_IsPlaying()) {
        const uint16_t v = BATTERY_Get10mV();
        if (!sLowBattery && v < LOW_BAT_ON_10MV) {
            sLowBattery = true;
            sLowBatteryBeepTicks = 0;   // first beep as soon as the channel allows
            sDirty = true;
        } else if (sLowBattery && v >= LOW_BAT_OFF_10MV) {
            sLowBattery = false;
            sDirty = true;
        }
    }

    if (!sLowBattery)
        return;
    if (sLowBatteryBeepTicks > 0) {
        sLowBatteryBeepTicks--;
        return;
    }
    // Never over an alarm, a menu preview or a busy channel
    if (ALARM_IsRunning() || AUDIO_IsPlaying() || sPagerMenuActive || RADIO_IsSleeping()
        || RADIO_IsTransmitting()
        || RADIO_IsMonitoring() || sRssi_dBm >= LOW_BAT_QUIET_DBM)
        return;
    AUDIO_PlayTone(LOW_BAT_BEEP_HZ, LOW_BAT_BEEP_MS);
    sLowBatteryBeepTicks = LOW_BAT_BEEP_TICKS;
}

static void Blit(void)
{
    if (sBlinkOff) {
        for (uint8_t page = 0; page < LCD_PAGES; page++)
            GFX_InvertPage(page, 0, LCD_WIDTH - 1);
    }
    ST7565_Blit();
}

static char PagerMenuKey(KEY_Code_t k)
{
    if (k <= KEY_9)
        return '0' + (k - KEY_0);

    switch (k) {
    case KEY_EXIT:
        return '\x1B';
    case KEY_STAR:
    case KEY_F:
        return 'R';
    case KEY_UP:
        return '+';
    case KEY_DOWN:
        return '-';
    case KEY_MENU:
        return '\r';
    default:
        return '\0';
    }
}

// Apply the channel number typed on the home screen
static void ApplyChannelEntry(void)
{
    uint16_t number = 0;
    for (uint8_t i = 0; i < sChanLen; i++)
        number = (uint16_t)(number * 10 + (uint8_t)(sChanEntry[i] - '0'));
    sChanLen = 0;
    sDirty = true;

    RadioChannel_t channel;
    if (number >= 1 && number <= CHANNEL_COUNT
        && CHANNEL_Read((uint8_t)(number - 1), &channel)
        && CHANNEL_ApplyToSettings((uint8_t)(number - 1), &channel)) {
        SETTINGS_Save();
        RADIO_Apply();
    } else {
        ShowNotice("NO SUCH CHANNEL");
    }
}

static void SwitchChannel(int direction)
{
    const uint8_t start = gSettings.channel_number > 0
        ? gSettings.channel_number - 1 : CHANNEL_COUNT - 1;
    uint8_t index;
    RadioChannel_t channel;

    if (CHANNEL_FindNext(start, direction, &index, &channel)
        && CHANNEL_ApplyToSettings(index, &channel)) {
        SETTINGS_Save();
        RADIO_Apply();
    }
}

static void HandleTxPinKey(KEY_Code_t k)
{
    if (k <= KEY_9) {   // KEY_0 is the first key code
        sTxPinDigits[sTxPinCount++] = (uint8_t)(k - KEY_0);
        if (sTxPinCount >= 4) {
            sTxPinEntry = false;
            if (SETTINGS_CheckTxPin(sTxPinDigits)) {
                sTxMode = true;
                // transmitting makes sense only while listening; not saved, so a restart
                // brings back the configured mode
                if (gSettingsPager.mode == PAGER_MODE_STANDARD)
                    gSettingsPager.mode = PAGER_MODE_LISTENING;
                ShowNotice("TX MODE ON");
            } else {
                ShowNotice("WRONG PIN");
            }
            memset(sTxPinDigits, 0, sizeof(sTxPinDigits));
        }
    } else if (k == KEY_DOWN && sTxPinCount > 0) {
        sTxPinCount--;
    } else if (k == KEY_EXIT) {
        sTxPinEntry = false;
    }
    sDirty = true;
}

// "*" short press: Pager-Mode -> Pager+Radio -> Radio-Mode -> Pager-Mode
static void TogglePagerMode(void)
{
    switch (gSettingsPager.mode) {
    case PAGER_MODE_STANDARD:  gSettingsPager.mode = PAGER_MODE_LISTENING; break;
    case PAGER_MODE_LISTENING: gSettingsPager.mode = PAGER_MODE_DISABLED;  break;
    default:                   gSettingsPager.mode = PAGER_MODE_STANDARD;  break;
    }
    SETTINGS_PAGER_Save();
    ShowNotice(ModeLabel());
}

static void HandleKey(KeyEvent_t ev)
{
    const KEY_Code_t k = ev.key;

    // The release of PTT always ends a transmission or the monitor, even with the keys locked
    if (k == KEY_PTT && ev.type == KEV_RELEASE) {
        RADIO_TxStop();   // also lifts the block after the 60 s limit
        RADIO_SetMonitor(false);
        sDirty = true;
        return;
    }

    // F long: lock / unlock (not inside the pager menu, where F types the R tone)
    if (!sPagerMenuActive && k == KEY_F && ev.type == KEV_LONG && !RADIO_IsTransmitting()) {
        sLocked = !sLocked;
        sTxPinEntry = false;
        sStarLong = false;
        sStarWindowTicks = 0;
        sMenuShortArmed = false;
        FM_ClearArmed();
        sHomeFArmed = false;
        ShowNotice(sLocked ? "KEYS LOCKED" : "KEYS UNLOCKED");
        return;
    }
    if (sLocked) {
        // What the lock lets through: PTT silences a running alarm, EXIT acknowledges
        // the alarm window (silence first, then close), as with unlocked keys
        if (ev.type == KEV_PRESS && gSettingsPager.mode != PAGER_MODE_DISABLED) {
            if (k == KEY_EXIT && ALARM_IsScreenVisible()) {
                ALARM_Acknowledge();
                sAlarmScroll = 0;
                sDirty = true;
            } else if (k == KEY_PTT && ALARM_Silence()) {
                sDirty = true;
            }
        }
        return;
    }

    if (sTxPinEntry) {
        if (ev.type == KEV_PRESS)
            HandleTxPinKey(k);
        return;
    }

    // Confirmation to delete the alarm history
    if (sClearConfirm) {
        if (ev.type == KEV_PRESS && k == KEY_MENU) {
            ALARM_ClearHistory();
            sAlarmScroll = 0;
            sClearConfirm = false;
            ShowNotice("HISTORY DELETED");
        } else if (ev.type == KEV_PRESS && k == KEY_EXIT) {
            sClearConfirm = false;
        }
        sDirty = true;
        return;
    }

    // FM radio: it takes the keys while it is open (not inside the pager menu)
    if (FM_IsActive() && !sPagerMenuActive && FM_HandleKey(ev)) {
        sDirty = true;
        return;
    }

    // F short press on the home screen opens the FM radio (long press = key lock)
    if (!sPagerMenuActive && !FM_IsActive() && k == KEY_F) {
        if (ev.type == KEV_PRESS) {
            sHomeFArmed = true;
        } else if (ev.type == KEV_RELEASE && sHomeFArmed) {
            sHomeFArmed = false;
            if (!RADIO_IsTransmitting() && !ALARM_IsRunning()
                && !(gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_IsScreenVisible())) {
                FM_Start();
                sDirty = true;
            }
        }
        return;
    }

    // Number keys on the home screen type a channel number (1..200): applied after the third
    // digit or after a short pause; EXIT cancels
    if (!sPagerMenuActive && k <= KEY_9 && ev.type == KEV_PRESS && gSettingsPager.channel_switch
        && !(gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_IsScreenVisible())) {
        if (sChanLen < 3) {
            sChanEntry[sChanLen++] = (char)('0' + (k - KEY_0));
            sChanTicks = 150;
            sDirty = true;
            if (sChanLen == 3)
                ApplyChannelEntry();
        }
        return;
    }
    if (!sPagerMenuActive && sChanLen > 0 && k == KEY_EXIT && ev.type == KEV_PRESS) {
        sChanLen = 0;
        sDirty = true;
        return;
    }

    // "*" held long, then PTT: switch the transmit mode on (PIN) or off
    if (!sPagerMenuActive && k == KEY_STAR) {
        if (ev.type == KEV_PRESS) {
            sStarShortArmed = true;
        } else if (ev.type == KEV_LONG) {
            sStarLong = true;
            sStarShortArmed = false;
        } else if (ev.type == KEV_RELEASE) {
            if (sStarLong)
                sStarWindowTicks = TX_STAR_WINDOW_TICKS;
            else if (sStarShortArmed && SETTINGS_PAGER_GetModeSwitching())
                TogglePagerMode();
            sStarLong = false;
            sStarShortArmed = false;
            return;
        }
    }

    // MENU: a long press opens the pager menu, a short press (seen on release) opens the
    // alarm screen
    if (k == KEY_MENU) {
        if (ev.type == KEV_PRESS) {
            sMenuShortArmed = !sPagerMenuActive;
        } else if (ev.type == KEV_LONG) {
            sMenuShortArmed = false;
        } else if (ev.type == KEV_RELEASE && sMenuShortArmed) {
            sMenuShortArmed = false;
            if (gSettingsPager.mode != PAGER_MODE_DISABLED && !ALARM_IsScreenVisible()
                && ALARM_ShowHistory()) {
                sAlarmScroll = 0;
                sDirty = true;
            }
            return;
        }
    }

    if (sPagerMenuActive) {
        if (ev.type == KEV_PRESS
            || (ev.type == KEV_REPEAT && (k == KEY_UP || k == KEY_DOWN)
                && MENU_PAGER_AcceptsRepeat())) {
            const char key = PagerMenuKey(k);
            if (key && MENU_PAGER_HandleKey(key)) {
                if (!MENU_PAGER_IsActive()) {
                    sPagerMenuActive = false;
                }
                sDirty = true;
            }
        }
        return;
    }

    if (k == KEY_MENU && ev.type == KEV_LONG) {
        sPagerMenuActive = true;
        MENU_PAGER_Init();
        sDirty = true;
        return;
    }

    if ((k == KEY_SIDE1 || k == KEY_SIDE2)
        && (ev.type == KEV_PRESS || ev.type == KEV_REPEAT)) {
        const uint8_t previous = gSettings.squelch;
        if (k == KEY_SIDE1 && gSettings.squelch < 9)
            gSettings.squelch++;
        else if (k == KEY_SIDE2 && gSettings.squelch > 0)
            gSettings.squelch--;

        if (gSettings.squelch != previous) {
            SETTINGS_Save();
            RADIO_Apply();
            strcpy(sSquelchText, "SQUELCH ");
            sSquelchText[8] = (char)('0' + gSettings.squelch);
            sSquelchText[9] = '\0';
            ShowNotice(sSquelchText);
        }
        return;
    }

    // In pager mode, EXIT acknowledges the alarm
    // A running alarm is silenced at once; otherwise a short press closes the screen on release
    // and a long press asks to delete the history.
    if (k == KEY_EXIT) {
        const bool alarm_screen = gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_IsScreenVisible();
        if (ev.type == KEV_PRESS && alarm_screen) {
            if (ALARM_Silence())
                sDirty = true;
            else
                sExitPending = true;
        } else if (ev.type == KEV_LONG && sExitPending) {
            sExitPending = false;
            if (ALARM_GetHistoryCount() > 0)
                sClearConfirm = true;
            sDirty = true;
        } else if (ev.type == KEV_RELEASE && sExitPending) {
            sExitPending = false;
            if (alarm_screen) {
                ALARM_Acknowledge();
                sAlarmScroll = 0;
                sDirty = true;
            }
        }
        return;
    }

    // UP/DOWN scroll the alarm screen; on the home screen they change the channel if the
    // pager menu allows it
    if ((k == KEY_UP || k == KEY_DOWN)
        && (ev.type == KEV_PRESS || ev.type == KEV_REPEAT)) {
        if (gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_IsScreenVisible()) {
            ScrollAlarmScreen(k == KEY_DOWN);
            sDirty = true;
        } else if (gSettingsPager.channel_switch) {
            // held key: KEV_REPEAT every 100 ms scrolls quickly through the channels
            SwitchChannel(k == KEY_UP ? 1 : -1);
            sDirty = true;
        }
        return;
    }

    if (k == KEY_PTT) {
        if (ev.type == KEV_PRESS) {
            if (sStarWindowTicks > 0) {
                sStarWindowTicks = 0;
                if (sTxMode) {
                    sTxMode = false;
                    ShowNotice("TX MODE OFF");
                } else {
                    sTxPinEntry = true;
                    sTxPinCount = 0;
                }
                sDirty = true;
                return;
            }
            // In pager mode, PTT silences a running alarm; it never closes the alarm screen
            if (gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_Silence()) {
                sDirty = true;
                return;
            }
            if (sTxMode) {
                RadioChannel_t channel;
                if (gSettings.channel_number == 0
                    || !CHANNEL_Read(gSettings.channel_number - 1, &channel)) {
                    ShowNotice("NO CHANNEL");
                } else {
                    switch (RADIO_TxStart(&channel)) {
                    case RADIO_TX_OK:             break;
                    case RADIO_TX_BAD_FREQUENCY:  ShowNotice("NO TX ON THIS QRG"); break;
                    case RADIO_TX_NO_CALIBRATION: ShowNotice("NO TX CALIBRATION"); break;
                    case RADIO_TX_UNSUPPORTED:    ShowNotice("TX NOT SUPPORTED"); break;
                    default:                      ShowNotice("TX BLOCKED"); break;
                    }
                }
            } else {
                RADIO_SetMonitor(true);
            }
        }
        sDirty = true;
        return;
    }
}

// ---------------------------------------------------------------- drawing

// "7.8V", rounded to one decimal
static void FormatVolts(uint16_t v10mV, char *out)
{
    const uint16_t tenths = (uint16_t)((v10mV + 5) / 10);
    U32ToDec(tenths / 10, out, tenths >= 100 ? 2 : 1);
    char *p = out + strlen(out);
    *p++ = '.';
    U32ToDec(tenths % 10, p, 1);
    strcat(out, "V");
}

void APP_DrawBattery(unsigned char right_x)
{
    char buf[12];
    if (sLowBattery) {
        GFX_TextRight(right_x, 0, "LOW BAT");
    } else if (SETTINGS_PAGER_GetBatterySymbol()) {
        const uint16_t v = BATTERY_Get10mV();
        const uint8_t fill = v <= 640 ? 0 : (v >= 820 ? 10 : (uint8_t)((v - 640) / 18));
        const uint8_t bx = (uint8_t)(right_x - 13);
        GFX_Battery(bx, 0, fill);
    } else {
        FormatVolts(BATTERY_Get10mV(), buf);
        GFX_TextRight(right_x, 0, buf);
    }
}

// Padlock for the key lock, 7 x 7 px on the status line (one byte per column, bit 0 = top)
static void DrawLockIcon(uint8_t x)
{
    static const uint8_t icon[7] = { 0x78, 0x7E, 0x79, 0x49, 0x79, 0x7E, 0x78 };
    for (uint8_t i = 0; i < 7; i++)
        gFrameBuffer[0][x + i] = icon[i];
}

static void DrawStatusLine(void)
{
    char buf[24];
    char mode[CHANNEL_MODE_TEXT_LENGTH];
    const RadioChannel_t tuned = {
        .modulation = gSettings.modulation,
        .bandwidth = gSettings.bandwidth,
    };
    CHANNEL_FormatMode(&tuned, mode);
    // squelch level behind the modulation, e.g. "NFM  SQ3"; one blank less while the keys are
    // locked, which makes room for the padlock
    strcat(mode, sLocked ? " SQ" : "  SQ");
    const size_t mode_length = strlen(mode);
    mode[mode_length] = (char)('0' + gSettings.squelch);
    mode[mode_length + 1] = '\0';
    GFX_Text(0, 0, mode);
    const uint8_t mode_end = GFX_TextWidth(mode);

    // right side: battery (volts or symbol) and the channel number. The number sits at the
    // right edge in a field of three digits, so the battery does not move when the number
    // gets two or three digits. While a number is typed it shows the digits.
    char channel[5];
    channel[0] = '\0';
    if (sChanLen > 0) {
        strncat(channel, sChanEntry, sChanLen);
        strcat(channel, "_");
    } else if (gSettings.channel_number > 0) {
        U32ToDec(gSettings.channel_number, channel,
                 gSettings.channel_number >= 100 ? 3 : (gSettings.channel_number >= 10 ? 2 : 1));
    } else {
        strcpy(channel, "--");
    }
    GFX_TextRight(LCD_WIDTH, 0, channel);

    const uint8_t field = 3 * (GFX_CHAR_W + 1);   // width of three digits
    uint8_t battery_left = LCD_WIDTH;
    if (SETTINGS_PAGER_GetBatterySymbol() && !sLowBattery) {
        // 6.4 V (empty) .. 8.2 V (full) on the 2S pack, in 10 steps, two blanks before the number
        const uint16_t v = BATTERY_Get10mV();
        const uint8_t fill = v <= 640 ? 0 : (v >= 820 ? 10 : (uint8_t)((v - 640) / 18));
        battery_left = (uint8_t)(LCD_WIDTH - field - 2 * (GFX_CHAR_W + 1) - 13);
        GFX_Battery(battery_left, 0, fill);
    } else {
        if (sLowBattery)
            strcpy(buf, "LOW BAT");
        else
            FormatVolts(BATTERY_Get10mV(), buf);
        GFX_TextRight((uint8_t)(LCD_WIDTH - field - (GFX_CHAR_W + 1)), 0, buf);   // one blank
        battery_left = (uint8_t)(LCD_WIDTH - field - (GFX_CHAR_W + 1) - GFX_TextWidth(buf));
    }
    // key lock: padlock centered in the gap between the mode text and the battery (7 px wide,
    // at least one blank on each side; not shown when "LOW BAT" or a long mode text fill it)
    if (sLocked && battery_left >= mode_end + 9)
        DrawLockIcon((uint8_t)(mode_end + (battery_left - mode_end - 7) / 2));
    GFX_HLine(0, LCD_WIDTH - 1, 9);
}

static void FormatFrequency(uint32_t frequency, char *out)
{
    const uint32_t mhz = frequency / 100000;
    char fraction[FRAC_DIGITS + 1];
    U32ToDec(mhz, out, mhz >= 1000 ? 4 : (mhz >= 100 ? 3 : (mhz >= 10 ? 2 : 1)));
    strcat(out, ".");
    U32ToDec(frequency % 100000, fraction, FRAC_DIGITS);
    strcat(out, fraction);
    strcat(out, " MHz");
}

// Pixel rows of the two dual watch lines: the CH1 name is double height (14 px), its label and
// "TX" use the small font like CH2, centered beside it
#define DUAL_ROW1_Y       12
#define DUAL_ROW1_SMALL_Y 15
#define DUAL_ROW2_Y       31

// Dual watch: both channels as two lines, "CH1: NAME" (the frequency when there is no
// name); the one the receiver holds while audio is open is inverted
// Returns true if "TX" was drawn next to the selected channel (transmit mode on)
// Channel read for drawing. Two keys pressed in one keyboard column short SCL to SDA of the
// EEPROM bus, so the read fails; while a key is down the last good copy is shown instead.
static bool ReadChannelForDisplay(uint8_t number, RadioChannel_t *channel)
{
    static struct { uint8_t number; RadioChannel_t channel; } cache[2];
    static uint8_t next;

    if (number == 0)
        return false;
    if (CHANNEL_Read((uint8_t)(number - 1), channel)) {
        uint8_t slot = cache[0].number == number ? 0 : (cache[1].number == number ? 1 : next);
        if (cache[0].number != number && cache[1].number != number)
            next ^= 1;
        cache[slot].number = number;
        cache[slot].channel = *channel;
        return true;
    }
    if (INPUT_IsKeyDown()) {
        for (uint8_t i = 0; i < 2; i++) {
            if (cache[i].number == number) {
                *channel = cache[i].channel;
                return true;
            }
        }
    }
    return false;
}

static bool DrawDualRow(bool primary, uint8_t number, bool held)
{
    RadioChannel_t channel;
    char line[24];
    line[0] = '\0';
    // "CH1:" / "CH2:" sits at the left edge, the name is centered on the screen as far as
    // the label allows
    const char *label = primary ? "CH1:" : "CH2:";
    const uint8_t label_width = GFX_TextWidth(label) + 3;
    const uint8_t max_chars = (uint8_t)((LCD_WIDTH - label_width) / (GFX_CHAR_W + 1));
    if (ReadChannelForDisplay(number, &channel)) {
        if (channel.name[0]) {
            uint8_t n = 0;
            for (uint8_t i = 0; channel.name[i] && i < CHANNEL_NAME_LENGTH && n < max_chars; i++) {
                const char c = channel.name[i];
                line[n++] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
            }
            line[n] = '\0';
        } else {
            FormatFrequency(channel.frequency, line);
        }
    } else {
        strcpy(line, "--");
    }
    const uint8_t width = GFX_TextWidth(line);
    uint8_t x = width < LCD_WIDTH ? (uint8_t)((LCD_WIDTH - width) / 2) : 0;
    if (x < label_width)
        x = label_width;

    // The selected channel is a little larger (12 px) than the dual watch channel (8 px)
    bool tx_shown = false;
    if (primary) {
        GFX_TextPx(0, DUAL_ROW1_SMALL_Y, label);
        GFX_TextTallPx(x, DUAL_ROW1_Y, line);
        const uint8_t tag_x = (uint8_t)(LCD_WIDTH - 2 * (GFX_CHAR_W + 1) + 1);   // right aligned
        if (sTxMode && x + width + 3 <= tag_x) {
            GFX_TextPx(tag_x, DUAL_ROW1_SMALL_Y, "TX");
            tx_shown = true;
        }
        if (held)
            GFX_InvertRows(DUAL_ROW1_Y - 1, DUAL_ROW1_Y + 14, 0, LCD_WIDTH - 1);
    } else {
        GFX_TextPx(0, DUAL_ROW2_Y, label);
        GFX_TextPx(x, DUAL_ROW2_Y, line);
        if (held)
            GFX_InvertRows(DUAL_ROW2_Y - 1, DUAL_ROW2_Y + 7, 0, LCD_WIDTH - 1);
    }
    return tx_shown;
}

static void DrawChannelHome(void)
{
    RadioChannel_t channel;
    bool dual_tx_shown = false;   // transmit mode shown beside the channel
    if (RADIO_IsDualWatchActive()) {
        const bool held = RADIO_IsAudioOpen() || RADIO_IsMonitoring();
        dual_tx_shown = DrawDualRow(true, gSettings.channel_number, held && !RADIO_IsDualWatchSecond());
        DrawDualRow(false, SETTINGS_GetDualWatch(), held && RADIO_IsDualWatchSecond());
    } else if (!ReadChannelForDisplay(gSettings.channel_number, &channel)) {
        GFX_Text(0, 1, "NO CHANNEL");
        GFX_BigText(3, 2, "NO CHANNEL");
    } else {
        char label[CHANNEL_NAME_LENGTH + 1];
        char frequency[20];

        uint8_t name_length = 0;
        while (channel.name[name_length] && name_length < CHANNEL_NAME_LENGTH) {
            char c = channel.name[name_length];
            if (c >= 'a' && c <= 'z')
                c -= 'a' - 'A';
            label[name_length++] = c;
        }
        label[name_length] = '\0';

        const uint8_t visible_length = name_length > 9 ? 9 : name_length;
        const uint8_t name_width = visible_length
            ? visible_length * GFX_BIG_TEXT_CHAR_W - 2 : 0;
        const uint8_t name_x = name_width < LCD_WIDTH ? (LCD_WIDTH - name_width) / 2 : 0;
        GFX_BigText(name_x, 2, label);

        FormatFrequency(channel.frequency, frequency);
        const uint8_t frequency_width = GFX_TextWidth(frequency);
        const uint8_t frequency_x = frequency_width < LCD_WIDTH ? (LCD_WIDTH - frequency_width) / 2 : 0;
        GFX_Text(frequency_x, 4, frequency);
        if (sTxMode) {
            // right of the frequency: "TX-ON", or "TX" when that is too wide
            const uint8_t room = (uint8_t)(LCD_WIDTH - frequency_x - frequency_width);
            const char *tag = room >= 5 * (GFX_CHAR_W + 1) + 3 ? "TX-ON"
                : (room >= 2 * (GFX_CHAR_W + 1) + 2 ? "TX" : NULL);
            if (tag) {
                GFX_TextRight(LCD_WIDTH, 4, tag);
                dual_tx_shown = true;
            }
        }
    }

    if (RADIO_IsTransmitting())
        GFX_TextRight(LCD_WIDTH, 5, "TX");
    else if (RADIO_IsMonitoring())
        GFX_TextRight(LCD_WIDTH, 5, "MON");
    else if (RADIO_IsAudioOpen())
        GFX_TextRight(LCD_WIDTH, 5, RADIO_IsDualWatchSecond() ? "RX DW" : "RX");

    // the key lock is a padlock on the status line; "TX-ON" only lands here without room beside the channel
    if (sTxMode && !dual_tx_shown)
        GFX_Text((uint8_t)((LCD_WIDTH - GFX_TextWidth("TX-ON")) / 2), 5, "TX-ON");

    if (sNoticeTicks) {
        const uint8_t width = GFX_TextWidth(sNotice);
        GFX_Text(width < LCD_WIDTH ? (LCD_WIDTH - width) / 2 : 0, 6, sNotice);
    } else if (SETTINGS_PAGER_GetModeSwitching()) {
        const char *label = ModeLabel();
        GFX_Text((uint8_t)((LCD_WIDTH - GFX_TextWidth(label)) / 2), 6, label);
    }
}

static void DrawTxPin(void)
{
    char progress[5] = "____";

    GFX_Clear();
    GFX_Text(0, 0, "TX MODE");
    GFX_Text(0, 2, "Transmit PIN:");
    for (uint8_t i = 0; i < sTxPinCount; i++)
        progress[i] = '*';
    GFX_Text(0, 3, progress);
    GFX_Text(0, 6, "DOWN=Back");
    GFX_Text(0, 7, "EXIT=Cancel");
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

static void DrawAlarmScreen(void)
{
    char line[4 + PAGER_SEQUENCE_NAME_LENGTH + 1];

    GFX_Clear();
    if (sClearConfirm) {
        GFX_Text(0, 0, "ALARM HISTORY");
        GFX_Text(0, 3, "Delete alarm history?");
        GFX_Text(0, 7, "MENU=Yes EXIT=No");
        return;
    }
    const char *title = ALARM_GetEventCount() > 0 ? "ALARM" : "HISTORY";
    GFX_Text(0, 0, title);

    // right side of the header: scroll position and age of the top entry, "2/5 12m ago".
    // Parts that do not fit next to the title are dropped: " ago", then the position.
    const uint8_t total = AlarmRowCount();
    const uint8_t max_scroll = total > ALARM_ROWS_VISIBLE ? total - ALARM_ROWS_VISIBLE : 0;
    if (sAlarmScroll > max_scroll)
        sAlarmScroll = max_scroll;
    char pos[10];
    pos[0] = '\0';
    if (total > ALARM_ROWS_VISIBLE) {
        AppendNumber(pos, sAlarmScroll + 1u);
        strcat(pos, "/");
        AppendNumber(pos, total);
        strcat(pos, " ");
    }
    char age[8];
    age[0] = '\0';
    bool restored = false;
    AlarmEntry_t top;
    for (uint8_t r = sAlarmScroll; r < total; r++) {
        const AlarmRowKind_t kind = AlarmGetRow(r, &top);
        if (kind == ROW_ENTRY) {
            restored = top.restored;
            if (!restored) {
                const uint32_t now = ALARM_GetUptimeSeconds();
                AppendAge(age, now > top.time_s ? now - top.time_s : 0);
            }
            break;
        }
        if (kind == ROW_NONE)
            break;
    }
    char head[24];
    const uint8_t room = (uint8_t)(LCD_WIDTH - GFX_TextWidth(title) - (GFX_CHAR_W + 1));
    for (uint8_t attempt = 0; attempt < 4; attempt++) {
        head[0] = '\0';
        if (attempt < 2)
            strcat(head, pos);
        strcat(head, restored ? "earlier" : age);
        if ((attempt & 1) == 0 && !restored && age[0] != '\0')
            strcat(head, " ago");
        if (GFX_TextWidth(head) <= room)
            break;
        if (attempt == 3)
            head[0] = '\0';
    }
    GFX_TextRight(LCD_WIDTH, 0, head);

    for (uint8_t row = 0; row < ALARM_ROWS_VISIBLE && sAlarmScroll + row < total; row++) {
        const uint8_t page = 1 + row * 2;
        AlarmEntry_t entry;
        const AlarmRowKind_t kind = AlarmGetRow(sAlarmScroll + row, &entry);
        if (kind == ROW_SEPARATOR) {
            GFX_HLine(0, LCD_WIDTH - 1, page * 8 + 7);
            continue;
        }
        if (kind == ROW_NONE)
            break;

        char name[PAGER_SEQUENCE_NAME_LENGTH + 1];
        SETTINGS_PAGER_GetName(entry.id, name);
        if (name[0] == '\0')
            SETTINGS_PAGER_GetCodeText(entry.id, name);
        U32ToDec(entry.number, line, 2);
        strcat(line, ". ");
        strcat(line, name);
        GFX_TextTall(0, page, line);
    }

    GFX_Text(0, 7, ALARM_IsRunning() ? "EXIT to ACK" : "EXIT to close");
    if (total > ALARM_ROWS_VISIBLE)
        GFX_TextRight(LCD_WIDTH, 7, "UP/DN");
}

static void Render(void)
{
    if (sTxPinEntry) {
        DrawTxPin();
        Blit();
        return;
    }

    if (sPagerMenuActive) {
        MENU_PAGER_Draw();
        Blit();
        return;
    }

    if (FM_IsActive()) {
        FM_Draw();
        Blit();
        return;
    }

    // Show alarm status if pager mode is active and alarm active
    if (gSettingsPager.mode != PAGER_MODE_DISABLED && ALARM_IsScreenVisible()) {
        DrawAlarmScreen();
        Blit();
        return;
    }

    GFX_Clear();
    DrawStatusLine();
    DrawChannelHome();
    DrawRssi();

    Blit();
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
    FM_Init();
    RADIO_ApplyVolume();
    ALARM_Init();
    ZVEI_Init();
    MENU_PAGER_Init();
    RadioChannel_t channel;
    if (gSettings.channel_number > 0
        && CHANNEL_Read(gSettings.channel_number - 1, &channel)
        && CHANNEL_ApplyToSettings(gSettings.channel_number - 1, &channel)) {
        SETTINGS_Save();
        RADIO_Apply();
    }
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

    if (sStarWindowTicks > 0)
        sStarWindowTicks--;
    if (sChanLen > 0 && sChanTicks > 0 && --sChanTicks == 0)
        ApplyChannelEntry();
    if (sNoticeTicks > 0 && --sNoticeTicks == 0)
        sDirty = true;

    FM_Tick10ms();
    if (FM_IsActive()) {
        static uint8_t fmRedrawTicks;
        if (++fmRedrawTicks >= 10) {   // frequency during the seek, signal bar
            fmRedrawTicks = 0;
            sDirty = true;
        }
    }
    CONSOLE_Poll();
    // The receiver may only nap while nobody looks at or operates the device
    RADIO_SetPowerSaveAllowed(!DisplayLit() && !sPagerMenuActive && !FM_IsActive());
    RADIO_Poll();
    AUDIO_Tick10ms();   // also drives menu previews when the pager is disabled

    // Pager mode: tick alarm and check for ZVEI codes
    if (gSettingsPager.mode != PAGER_MODE_DISABLED) {
        ALARM_Tick10ms();
        ZVEI_Tick10ms();

        // Check if 5-tone has been detected and matches one of our sequences
        if (ZVEI_GetState() == ZVEI_STATE_DETECTED) {
            bool matched = false;
            for (uint8_t i = 0; i < PAGER_SEQUENCE_COUNT; i++) {
                ZVEI_Code_t code;
                if (SETTINGS_PAGER_IsActive(i) && SETTINGS_PAGER_GetCode(i, &code)
                    && ZVEI_MatchesCode(&code)) {
                    matched = true;
                    sAlarmScroll = 0;
                    ALARM_Trigger(i, SETTINGS_PAGER_GetAlarmType(i),
                        SETTINGS_PAGER_GetDurationMs(i),
                        gSettingsPager.enable_post_alarm_rx ? PAGER_POST_ALARM_RX_MS : 0);
                }
            }

            // After a match the next alarm needs a complete new sequence;
            // otherwise keep the window so a late symbol can still complete it.
            if (matched)
                ZVEI_Reset();
            else
                ZVEI_Consume();
        }
    }

    if (++sRssiTicks >= RSSI_TICKS) {
        sRssiTicks = 0;
        const int16_t r = RADIO_GetRSSI_dBm();
        if (r != sRssi_dBm) {
            sRssi_dBm = r;
            // The RSSI changes constantly; nobody sees the redraw with the backlight off
            if (DisplayLit())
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

    if (RADIO_IsTransmitting() != sLastTx) {
        sLastTx = RADIO_IsTransmitting();
        sDirty = true;
        if (!sLastTx && BOARD_IsPttPressed())
            ShowNotice("TX TIME LIMIT");
    }

    UpdateLowBattery();
    UpdateReminder();
    UpdateBlinking();

    // The backlight stays under control of the blinking while an alarm runs
    if (!sBlinking && !sBacklightAlways && sBacklightTicks && --sBacklightTicks == 0)
        BOARD_SetBacklight(0);

    if (sDirty) {
        sDirty = false;
        Render();
    }
}

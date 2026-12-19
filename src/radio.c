// Receive-only control of the BK4819.
//
// The register sequences follow upstream RADIO_SetupRegisters(),
// RADIO_ConfigureSquelchAndOutputPower(), RADIO_SetModulation() and
// APP_StartListening(), reduced to a single VFO with no CTCSS/DCS, VOX,
// DTMF, scrambler or compander.

#include "alarm.h"
#include "board.h"
#include "audio.h"
#include "channel.h"
#include "console.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "driver/system.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"
#include "zvei.h"

// 100 Hz, 1k, 2.5k, 5k, 6.25k, 10k, 12.5k, 25k, 100k
const uint16_t RADIO_STEP_TABLE[RADIO_STEP_COUNT] = {
    10, 100, 250, 500, 625, 1000, 1250, 2500, 10000
};

// Chip limits (upstream BX4819_band1/band2 with "wide RX" enabled).
#define FREQ_MIN        1800000u    //   18 MHz
#define FREQ_GAP_LOWER 63000000u    //  630 MHz
#define FREQ_GAP_UPPER 84000000u    //  840 MHz
#define FREQ_MAX      130000000u    // 1300 MHz

// Factory squelch calibration tables (stock EEPROM layout, read-only).
#define SQUELCH_CAL_UHF 0x1E00
#define SQUELCH_CAL_VHF 0x1E60
#define SQUELCH_VHF_BELOW 17400000u  // 174 MHz
// Reject idle decoder hits near the measured -101 dBm noise floor. The
// squelch level is deliberately not part of this gate: raising it to quiet
// the audio must not make weak alarm calls undecodable.
#define ZVEI_RSSI_FLOOR_DBM (-97)

static bool sSquelchOpen;
#define DW_SETTLE_TICKS 3    // 30 ms until the RSSI after a retune can be trusted
#define DW_DWELL_TICKS  6    // 60 ms per channel
#define DW_HOLD_TICKS   200  // 2 s after the last carrier
static bool sDwValid;           // dual watch: a second channel is set and differs from the first
static uint8_t sRxModulation;   // modulation of the tuned channel (primary or dual watch)
static bool sMonitor;
static bool sAudioOpen;
static uint8_t sSquelchSampleTicks;
static uint8_t sSquelchHang;

#define SQUELCH_HANG_SAMPLES 10   // 200 ms

// ---- Receiver power saving (setting "RX power save", standard pager mode only) -------
//
// While nothing is going on and the display is dark, the BK4819 sleeps for
// PS_SLEEP_TICKS, then listens for at least PS_AWAKE_TICKS. A carrier at or above the
// decode floor keeps it awake until it has been gone for PS_HOLD_TICKS. A signal below
// that floor is rejected by the decode gate anyway, so nothing decodable is missed except
// the part of a transmission that falls into a sleep phase before its carrier is seen
// (at most about PS_SLEEP_TICKS + PS_SETTLE_TICKS). Tone IDs are normally sent twice.
#define PS_SLEEP_TICKS  20   // 200 ms
#define PS_AWAKE_TICKS  8    //  80 ms listening window
#define PS_SETTLE_TICKS 4    //  40 ms until the RSSI after wake-up can be trusted
#define PS_HOLD_TICKS   200  //   2 s after the last carrier (repeat IDs, short breaks)

static bool    sPsAllowed;       // set by the application: nobody is using the radio
static bool    sPsSleeping;
static uint8_t sPsTicks;         // ticks in the current phase
static uint8_t sPsHold;
static int16_t sLastRssi_dBm = -160;

// Transmit state (see "Transmit" below)
#define TX_CAL_BASE        0x1ED0
#define TX_MIC_CAL_BASE    0x1F80   // microphone tuning per sensitivity level
#define TX_MIC_LEVEL       4        // default level of the original firmware
#define TX_MAX_TICKS       6000     // 60 s, then the transmission is cut

static bool     sTx;
static bool     sTxBlocked;         // timeout hit: no new transmission before PTT was released
static uint16_t sTxTicks;
static void TxEnd(void);
bool RADIO_IsValidFrequency(uint32_t f)
{
    return (f >= FREQ_MIN && f < FREQ_GAP_LOWER) || (f >= FREQ_GAP_UPPER && f <= FREQ_MAX);
}

static bool     sDwOnSecond;
static uint8_t  sDwTicks;
static uint16_t sDwHold;
static uint32_t sDwFrequency;
static uint8_t  sDwModulation;
static uint8_t  sDwBandwidth;
static bool     sDwZvei;          // ZVEI counts on the dual watch channel
static bool     sPrimaryZvei = true;   // ... on the selected channel
static void DwTune(bool second);

// Dual watch with a restricted ZVEI channel: a channel is only visited while it matters.
// ZVEI tones count on it, or the audio is heard in the mode (squelch), or post-alarm RX.
static bool ZveiOn(bool second)
{
    return second ? sDwZvei : sPrimaryZvei;
}

static bool DwWanted(bool second)
{
    return ZveiOn(second) || gSettingsPager.mode != PAGER_MODE_STANDARD
        || ALARM_IsPostAlarmRxActive();
}

static bool DwSwitching(void)
{
    return sDwValid && DwWanted(false) && DwWanted(true);
}

static void PowerSaveWake(void)
{
    if (!sPsSleeping)
        return;
    sPsSleeping = false;
    sPsTicks = 0;

    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, true);
    BK4819_RX_TurnOn();
    // Do not rely on the chip keeping the decoder set-up through its sleep
    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_DTMF_5TONE_FOUND);
    BK4819_Enable5Tone();
    if (sDwValid)
        DwTune(!DwWanted(false));   // every window starts on the first channel that matters
}

static void PowerSaveSleep(void)
{
    sPsSleeping = true;
    sPsTicks = 0;
    BK4819_Sleep();
    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, false);
}

static bool PowerSaveEligible(void)
{
    return sPsAllowed && SETTINGS_PAGER_GetPowerSave()
        && !sMonitor && !sAudioOpen && !AUDIO_IsPlaying()
        && !ALARM_IsRunning() && !ALARM_HasPending() && !ALARM_IsPostAlarmRxActive()
        && ZVEI_GetState() == ZVEI_STATE_IDLE;
}

void RADIO_SetPowerSaveAllowed(bool allowed)
{
    sPsAllowed = allowed;
}

bool RADIO_IsSleeping(void)
{
    return sPsSleeping;
}

static bool sFm;      // FM broadcast radio plays (fm.c)
static bool sFmAmp;   // ... and wants the speaker amplifier

static void ApplyAudio(bool open)
{
    if (open) {
        static const BK4819_AF_Type_t af[MOD_COUNT] = {
            [MOD_FM]  = BK4819_AF_FM,
            [MOD_AM]  = BK4819_AF_AM,
            [MOD_USB] = BK4819_AF_BASEBAND2,
        };
        BK4819_SetAF(af[sRxModulation]);
        BOARD_SetAudioAmp(true);
    } else {
        BOARD_SetAudioAmp(sFmAmp);   // the FM radio may still use the speaker
        BK4819_SetAF(BK4819_AF_MUTE);
    }
    BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, open);
}

static void SetAudio(bool open)
{
    if (open == sAudioOpen)
        return;
    sAudioOpen = open;
    ApplyAudio(open);
}

// Level 0 = as before; the pager channel is much louder than the FM radio at the same
// volume knob, so the pager side can be turned down
void RADIO_ApplyVolume(void)
{
    static const uint8_t cut_db[PAGER_VOLUME_LEVELS] = { 0, 3, 6, 9, 12, 15, 18, 24 };
    static const uint8_t tone_gain[PAGER_VOLUME_LEVELS] = { 96, 68, 48, 34, 24, 17, 12, 6 };
    const uint8_t level = SETTINGS_PAGER_GetVolumeCut();
    BK4819_SetRxGain((uint8_t)(58 - 2 * cut_db[level]));
    BK4819_SetToneGain(tone_gain[level]);
}

void RADIO_SetFm(bool active)
{
    sFm = active;
    if (active)
        SetAudio(false);   // the pager channel stays silent while the radio plays
    sFmAmp = false;
    if (!AUDIO_IsPlaying())
        ApplyAudio(sAudioOpen);
}

void RADIO_SetFmAmp(bool on)
{
    sFmAmp = on && sFm;
    if (!AUDIO_IsPlaying())
        ApplyAudio(sAudioOpen);
}

bool RADIO_IsFm(void)
{
    return sFm;
}

void RADIO_RestoreAudio(void)
{
    ApplyAudio(sAudioOpen);
}

static void UpdateAudio(void)
{
    // A playing alarm tone owns the speaker path until it stops
    if (AUDIO_IsPlaying())
        return;
    if (sFm) {
        SetAudio(false);
        return;
    }

    const bool squelch_open = gSettings.squelch == 0 || sSquelchOpen;
    const bool pager_rx_enabled = gSettingsPager.mode != PAGER_MODE_STANDARD
        || ALARM_IsPostAlarmRxActive();
    SetAudio(sMonitor || (pager_rx_enabled && squelch_open));
}

static void ConfigureSquelch(uint32_t f)
{
    uint8_t open_rssi = 0, close_rssi = 0;
    uint8_t open_noise = 127, close_noise = 127;
    uint8_t open_glitch = 255, close_glitch = 255;

    if (gSettings.squelch > 0) {
        const uint16_t base = (f < SQUELCH_VHF_BELOW ? SQUELCH_CAL_VHF : SQUELCH_CAL_UHF) + gSettings.squelch;
        EEPROM_ReadBuffer(base + 0x00, &open_rssi,    1);
        EEPROM_ReadBuffer(base + 0x10, &close_rssi,   1);
        EEPROM_ReadBuffer(base + 0x20, &open_noise,   1);
        EEPROM_ReadBuffer(base + 0x30, &close_noise,  1);
        EEPROM_ReadBuffer(base + 0x40, &close_glitch, 1);
        EEPROM_ReadBuffer(base + 0x50, &open_glitch,  1);
        if (open_noise > 127)  open_noise = 127;
        if (close_noise > 127) close_noise = 127;
    }

    // Also mutes AF and re-enables the RX chain (BK4819_RX_TurnOn).
    BK4819_SetupSquelch(open_rssi, close_rssi, open_noise, close_noise, close_glitch, open_glitch);
}

static void UpdateSquelch(void)
{
    if (gSettings.squelch == 0) {
        sSquelchOpen = true;
        sSquelchSampleTicks = 0;
        return;
    }

    if (++sSquelchSampleTicks < 2)
        return;
    sSquelchSampleTicks = 0;

    // Levels 1-9 map to -107..-67 dBm. Sampled every 20 ms so speech is not clipped at
    // the start; the squelch stays open for a short hang time to avoid chopped audio.
    const int16_t open_threshold = -112 + 5 * gSettings.squelch;
    const int16_t close_threshold = open_threshold - 4;
    const int16_t rssi = BK4819_GetRSSI_dBm();
    if (rssi >= open_threshold || (sSquelchOpen && rssi > close_threshold)) {
        sSquelchOpen = true;
        sSquelchHang = SQUELCH_HANG_SAMPLES;
    } else if (sSquelchOpen && (sSquelchHang == 0 || --sSquelchHang == 0)) {
        sSquelchOpen = false;
    }
}

static void ConfigureModulation(uint8_t modulation)
{
    const bool am  = modulation == MOD_AM;
    const bool usb = modulation == MOD_USB;

    BK4819_SetRegValue(afDacGainRegSpec, 0xF);
    BK4819_WriteRegister(BK4819_REG_3D, usb ? 0 : 0x2AAB);
    BK4819_SetRegValue(afcDisableRegSpec, modulation != MOD_FM);

    BK4819_SetAGC(true);
    BK4819_InitAGC(am);
}

// ---- Dual watch (admin menu "Dual watch") ---------------------------------------------
//
// While the channel is quiet the receiver alternates between the selected channel and a
// second one, each with its own frequency, modulation and bandwidth. A carrier at or above
// the decode floor, an open squelch or a ZVEI decode in progress keeps it on that channel
// until the channel has been quiet for DW_HOLD_TICKS. Like the power saving, this can miss
// the first moments of a transmission (up to about 2 * DW_DWELL_TICKS); tone IDs are
// normally sent twice. With RX power save each listening window covers both channels.


static void DwLoad(void)
{
    RadioChannel_t channel;
    const uint8_t number = SETTINGS_GetDualWatch();

    sPrimaryZvei = !(gSettings.channel_number > 0
        && CHANNEL_Read((uint8_t)(gSettings.channel_number - 1), &channel) && !channel.zvei);

    sDwValid = number != 0 && number != gSettings.channel_number
        && CHANNEL_Read((uint8_t)(number - 1), &channel)
        && (channel.frequency != gSettings.frequency
            || channel.modulation != gSettings.modulation
            || channel.bandwidth != gSettings.bandwidth);
    if (sDwValid) {
        sDwFrequency  = channel.frequency;
        sDwModulation = channel.modulation;
        sDwBandwidth  = channel.bandwidth;
        sDwZvei       = channel.zvei;
    }
    sDwOnSecond = false;
    sDwTicks = 0;
    sDwHold = 0;
}

static void DwTune(bool second)
{
    const uint32_t f = second ? sDwFrequency : gSettings.frequency;
    const uint8_t modulation = second ? sDwModulation : gSettings.modulation;
    const uint8_t bandwidth = second ? sDwBandwidth : gSettings.bandwidth;

    sDwOnSecond = second;
    sDwTicks = 0;
    sRxModulation = modulation;

    BK4819_WriteRegister(BK4819_REG_3F, 0);
    BK4819_SetFilterBandwidth((BK4819_FilterBandwidth_t)bandwidth, false);
    BK4819_SetFrequency(f);
    ConfigureSquelch(f);
    BK4819_PickRXFilterPathBasedOnFrequency(f);
    ConfigureModulation(modulation);
    BK4819_WriteRegister(BK4819_REG_02, 0);
    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_DTMF_5TONE_FOUND);
    BK4819_Enable5Tone();

    sSquelchOpen = gSettings.squelch == 0;
    sSquelchSampleTicks = 0;
    sSquelchHang = 0;
}

// Called every tick while the receiver is awake: swap channels while both are quiet
static void DwPoll(void)
{
    if (!sDwValid)
        return;
    if (sDwTicks < 255)
        sDwTicks++;
    if (!DwSwitching()) {
        if (!DwWanted(sDwOnSecond))
            DwTune(!sDwOnSecond);   // park on the channel that matters
        return;
    }
    if (sTx || sFm || sMonitor || AUDIO_IsPlaying() || ALARM_IsRunning()
        || ZVEI_GetState() != ZVEI_STATE_IDLE) {
        sDwHold = DW_HOLD_TICKS;
        return;
    }

    const bool busy = sDwTicks >= DW_SETTLE_TICKS
        && ((gSettings.squelch != 0 && sSquelchOpen)
            || RADIO_GetRSSI_dBm() >= ZVEI_RSSI_FLOOR_DBM);
    if (busy)
        sDwHold = DW_HOLD_TICKS;
    else if (sDwHold > 0)
        sDwHold--;

    if (sDwHold == 0 && sDwTicks >= DW_DWELL_TICKS)
        DwTune(!sDwOnSecond);
}

bool RADIO_IsDualWatchActive(void)
{
    return sDwValid;
}

bool RADIO_IsDualWatchSecond(void)
{
    return sDwValid && sDwOnSecond;
}

void RADIO_Apply(void)
{
    const uint32_t f = gSettings.frequency;

    DwLoad();
    sRxModulation = gSettings.modulation;

    sPsSleeping = false;   // the set-up below wakes the chip completely
    sPsTicks = 0;
    sPsHold = 0;

    sSquelchOpen = gSettings.squelch == 0;
    sSquelchSampleTicks = 0;
    sSquelchHang = 0;
    SetAudio(false);

    BK4819_SetFilterBandwidth((BK4819_FilterBandwidth_t)gSettings.bandwidth, false);

    BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, false);
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);

    // Drain any pending interrupts, then mask everything while we reconfigure.
    while (BK4819_ReadRegister(BK4819_REG_0C) & 1u) {
        BK4819_WriteRegister(BK4819_REG_02, 0);
        SYSTEM_DelayMs(1);
    }
    BK4819_WriteRegister(BK4819_REG_3F, 0);

    BK4819_SetFrequency(f);
    ConfigureSquelch(f);
    BK4819_PickRXFilterPathBasedOnFrequency(f);
    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, true);

    BK4819_WriteRegister(BK4819_REG_48,
        (11u << 12) |   // undocumented
        ( 0u << 10) |   // AF RX gain 1: 0 dB
        (58u <<  4) |   // AF RX gain 2
        ( 8u <<  0));   // AF DAC gain

    BK4819_DisableScramble();
    BK4819_SetCompander(0);
    BK4819_DisableVox();
    ConfigureModulation(gSettings.modulation);

    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_DTMF_5TONE_FOUND);
    BK4819_Enable5Tone();

    UpdateAudio();
}

void RADIO_Init(void)
{
    BK4819_Init();
    RADIO_Apply();
}

void RADIO_Poll(void)
{
    if (sTx) {
        if (++sTxTicks >= TX_MAX_TICKS) {
            sTxBlocked = true;   // until RADIO_TxStop() at the release of PTT
            TxEnd();
        }
        return;
    }

    if (sPsSleeping) {
        // The chip does not answer register reads while it sleeps
        if (!PowerSaveEligible() || ++sPsTicks >= PS_SLEEP_TICKS)
            PowerSaveWake();
        return;
    }

    while (BK4819_ReadRegister(BK4819_REG_0C) & 1u) {
        const uint16_t status = BK4819_ReadRegister(BK4819_REG_02);
        BK4819_WriteRegister(BK4819_REG_02, 0);

        if (status & BK4819_REG_02_DTMF_5TONE_FOUND) {
            const uint8_t tone_code = BK4819_Get5ToneCode();
            const bool decode_allowed = BK4819_GetRSSI_dBm() >= ZVEI_RSSI_FLOOR_DBM;
            CONSOLE_OnRadioInterrupt(status, tone_code, decode_allowed);
            // The detector's clock only runs in pager mode (ZVEI_Tick10ms)
            if (decode_allowed && gSettingsPager.mode != PAGER_MODE_DISABLED
                && ZveiOn(sDwOnSecond)) {
                ZVEI_ProcessDetectedToneIndex(tone_code);
                ALARM_NotifyToneActivity();
            }
        } else {
            CONSOLE_OnRadioInterrupt(status, 0xFF, false);
        }
    }
    UpdateSquelch();
    DwPoll();
    UpdateAudio();

    if (!PowerSaveEligible()) {
        sPsTicks = PS_AWAKE_TICKS;   // may sleep at once when it becomes possible
        sPsHold = 0;
        return;
    }
    if (sPsTicks < 255)
        sPsTicks++;
    // With dual watch the window covers both channels and the RSSI counts after a retune
    if ((sDwValid ? sDwTicks : sPsTicks) >= PS_SETTLE_TICKS
        && RADIO_GetRSSI_dBm() >= ZVEI_RSSI_FLOOR_DBM)
        sPsHold = PS_HOLD_TICKS;
    else if (sPsHold > 0)
        sPsHold--;
    if (sPsHold == 0 && sPsTicks >= PS_AWAKE_TICKS
        && (!DwSwitching() || (sDwOnSecond && sDwTicks >= DW_DWELL_TICKS)))
        PowerSaveSleep();
}

// ---- Transmit ------------------------------------------------------------------------
//
// FM with the transmit settings of the CHIRP memory: frequency plus/minus offset, CTCSS tone,
// power level low/mid/high. The radio's calibration (EEPROM 0x1ED0: 16 bytes per band, three
// bytes per power level for the lower, middle and upper end of the band) sets the PA bias;
// without calibration there is no transmission. DCS, reversed frequencies and AM are not
// transmitted. Allowed: 136-174 MHz and 400-470 MHz, the TX ranges of the original firmware.

bool RADIO_IsTxFrequency(uint32_t f)
{
    return (f >= 13600000u && f <= 17399990u) || (f >= 40000000u && f <= 46999990u);
}

// CTCSS tones in 0.1 Hz, in the order of the CHIRP memory (code 0 = 67.0 Hz)
static const uint16_t sCtcssX10[CHANNEL_CTCSS_COUNT] = {
670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000, 1035, 1072, 1109, 1148, 1188, 1230, 1273, 1318, 1365, 1413, 1462, 1514, 1567, 1598, 1622, 1655, 1679, 1713, 1738, 1773, 1799, 1835, 1862, 1899, 1928, 1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541,
};

uint16_t RADIO_CtcssTenthHz(uint8_t index)
{
    return index < CHANNEL_CTCSS_COUNT ? sCtcssX10[index] : 0;
}

// Linear interpolation of the three calibration points of the band, 0 = not calibrated
static uint8_t TxBias(uint32_t f, uint8_t level)
{
    const bool vhf = f < 40000000u;
    const uint32_t lower  = vhf ? 13600000u : 40000000u;
    const uint32_t middle = vhf ? 15000000u : 43500000u;
    const uint32_t upper  = vhf ? 17399990u : 46999990u;
    uint8_t cal[3];

    EEPROM_ReadBuffer(TX_CAL_BASE + (vhf ? 2 : 5) * 0x10 + level * 3, cal, sizeof(cal));
    if ((cal[0] == 0 && cal[1] == 0 && cal[2] == 0)
        || (cal[0] == 0xFF && cal[1] == 0xFF && cal[2] == 0xFF)) {
        return 0;
    }

    int32_t bias;
    if (f <= lower) {
        bias = cal[0];
    } else if (f >= upper) {
        bias = cal[2];
    } else if (f <= middle) {
        bias = cal[0] + ((int32_t)cal[1] - cal[0]) * (int32_t)(f - lower) / (int32_t)(middle - lower);
    } else {
        bias = cal[1] + ((int32_t)cal[2] - cal[1]) * (int32_t)(f - middle) / (int32_t)(upper - middle);
    }
    return (uint8_t)(bias < 0 ? 0 : (bias > 255 ? 255 : bias));
}

bool RADIO_IsTransmitting(void)
{
    return sTx;
}

static void TxEnd(void)
{
    BK4819_EnterTxMute();
    BK4819_WriteRegister(BK4819_REG_36, 0x0022);   // PA bias off, as after BK4819_Init
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);
    BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, false);
    sTx = false;
    sTxTicks = 0;
    RADIO_Apply();   // complete receiver set-up again
}

RadioTxResult_t RADIO_TxStart(const RadioChannel_t *channel)
{
    const uint32_t f = channel->tx_frequency;

    if (sTx)
        return RADIO_TX_OK;
    if (sTxBlocked || sFm)
        return RADIO_TX_BLOCKED;
    if (channel->tx_unsupported || channel->modulation != MOD_FM
        || channel->frequency != gSettings.frequency)
        return RADIO_TX_UNSUPPORTED;
    if (f == 0 || !RADIO_IsTxFrequency(f))
        return RADIO_TX_BAD_FREQUENCY;
    if (AUDIO_IsPlaying() || ALARM_IsRunning())
        return RADIO_TX_BLOCKED;
    const uint8_t bias = TxBias(f, channel->tx_power);
    if (bias == 0)
        return RADIO_TX_NO_CALIBRATION;

    uint8_t mic = 15;
    EEPROM_ReadBuffer(TX_MIC_CAL_BASE + TX_MIC_LEVEL, &mic, 1);
    if (mic > 31)
        mic = 15;

    PowerSaveWake();
    SetAudio(false);
    sMonitor = false;

    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, false);
    BK4819_SetFrequency(f);
    BK4819_PrepareTransmit();
    SYSTEM_DelayMs(10);
    BK4819_PickRXFilterPathBasedOnFrequency(f);
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, true);
    SYSTEM_DelayMs(5);
    BK4819_SetupPowerAmplifier(bias, f);
    SYSTEM_DelayMs(10);
    if (channel->tx_ctcss)
        BK4819_SetCTCSSFrequency(sCtcssX10[channel->tx_ctcss - 1]);
    else
        BK4819_ExitSubAu();
    BK4819_SetMicGain(mic);
    BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, true);

    sTx = true;
    sTxTicks = 0;
    return RADIO_TX_OK;
}

void RADIO_TxStop(void)
{
    if (sTx)
        TxEnd();
    sTxBlocked = false;
}

void RADIO_SetMonitor(bool on)
{
    PowerSaveWake();
    if (on && sDwOnSecond && !sTx)
        DwTune(false);   // monitor the selected channel
    sMonitor = on;
    UpdateAudio();
}

bool RADIO_IsAudioOpen(void)  { return sAudioOpen; }
bool RADIO_IsMonitoring(void) { return sMonitor; }

bool RADIO_IsSquelchOpen(void) { return sSquelchOpen; }

int16_t RADIO_GetRSSI_dBm(void)
{
    if (!sPsSleeping && !sTx)
        sLastRssi_dBm = BK4819_GetRSSI_dBm();
    return sLastRssi_dBm;
}

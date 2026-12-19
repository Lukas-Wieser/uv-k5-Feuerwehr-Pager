#ifndef ALARM_H
#define ALARM_H

#include <stdbool.h>
#include <stdint.h>

// Alarm engine for pager mode.
//
// Several 5-tone sequences can trigger alarms shortly after each other. Every sequence
// (identified by its index) is one alarm event. Events are shown on the alarm screen
// in the order they were triggered; sound and blinking last as long as an event runs.
//
// Sound rules: a running audible alarm is never interrupted by a later one, silent
// alarms (ALARM_TYPE_NONE) never make sound and never stop sound. When the sound may
// start, the running audible event with the highest priority plays (low to high: 440 Hz,
// 880 Hz, woop, wail; the oldest one on a tie); when a sound ends the next one takes over.

typedef enum {
	ALARM_TYPE_TONE_440,     // 440 Hz beep
	ALARM_TYPE_TONE_880,     // 880 Hz beep
	ALARM_TYPE_SIREN_WOOP,   // Woop-woop siren tone
	ALARM_TYPE_SIREN_WAIL,   // Continuous wail siren
	ALARM_TYPE_NONE,         // Silent: screen blinks, no sound
	ALARM_TYPE_CUSTOM_1,     // Reserved (expandable)
	ALARM_TYPE_CUSTOM_2,
	ALARM_TYPE_COUNT
} AlarmType_t;

#define ALARM_MAX_EVENTS 16
#define ALARM_HISTORY_MAX 16

// EEPROM record of the newest alarms: 0x1BD0-0x1BFF lies between the CHIRP channel names
// (end 0x1BCF) and the DTMF contacts (0x1C00) and is not used by the stock layout. A CHIRP
// upload rewrites it with the contents of its own image, which only costs the list.
#define ALARM_PERSIST_ADDR 0x1BD0
#define ALARM_PERSIST_SIZE 48
#define ALARM_PERSIST_MAX  16

// One alarm as listed on the alarm screen
typedef struct {
	uint8_t  id;        // sequence index
	uint16_t number;    // running alarm number 1..999 (wraps)
	uint32_t time_s;    // seconds since power-up of the (last) trigger
	bool     restored;  // loaded from the EEPROM after a power-up: time_s is unknown
} AlarmEntry_t;
#define ALARM_DEFAULT_DURATION_MS 30000u

// Audible alarms start only after this long without a new matching 5-tone sequence:
// the BK4819 cannot listen while it plays a tone, and sequences often follow each
// other with a siren signal in between. Screen and blinking start immediately.
#define ALARM_SOUND_HOLDOFF_MS 7000u

// When a loud alarm may start (setting "Alarm Delay"):
//   TIMER   - after ALARM_SOUND_HOLDOFF_MS without a new sequence
//   SQUELCH - once the squelch has been closed for a moment, i.e. nobody is talking on
//             the channel; falls back to ALARM_SQUELCH_MAX_WAIT_MS if the channel stays busy
//             and to TIMER when the squelch level is 0 (squelch never closes)
typedef enum {
	ALARM_START_TIMER = 0,
	ALARM_START_SQUELCH = 1,
} AlarmStart_t;

// The BK4819 cannot listen while it plays a tone. A long alarm sound therefore pauses for
// a listening window every ALARM_LISTEN_PLAY_MS, long enough for one complete 5-tone
// sequence (about 350 ms, usually sent twice) plus the time the receiver needs to settle.
// A sequence that arrives in the window delays the sound as usual (ALARM_SOUND_HOLDOFF_MS
// or the squelch rule), and the channel audio is open meanwhile.
#define ALARM_LISTEN_PLAY_MS       6000u
#define ALARM_LISTEN_WINDOW_MS     1500u

#define ALARM_SQUELCH_QUIET_MS     1000u
#define ALARM_SQUELCH_MAX_WAIT_MS  60000u

// Initialize alarm system
void ALARM_Init(void);

// Trigger the alarm of a sequence. duration_ms is the maximum length (0 = default);
// PTT stops it earlier. Triggering a sequence that is already running extends it.
// post_alarm_rx_ms == 0 keeps the channel audio closed after alarms.
void ALARM_Trigger(uint8_t id, AlarmType_t type, uint16_t duration_ms, uint32_t post_alarm_rx_ms);

// Any decoded 5-tone symbol, also of a sequence that matches no alarm: while an alarm is
// waiting to start its sound (or the sound is paused for a listening window), more
// sequences are on their way, so keep listening instead of starting the sound.
void ALARM_NotifyToneActivity(void);

// Play the sound of an alarm type without triggering an alarm (settings menu).
// Ignored while an alarm is running or for ALARM_TYPE_NONE. Stop with ALARM_StopPreview().
void ALARM_Preview(AlarmType_t alarm_type, uint16_t duration_ms);
void ALARM_StopPreview(void);

// EXIT or PTT: stop sound and blinking of all running alarms (the alarm screen stays).
// Returns false if no alarm was running.
bool ALARM_Silence(void);

// EXIT: silence running alarms; if none are running, dismiss the alarm screen and move
// its alarms to the history.
void ALARM_Acknowledge(void);

// True while the alarm message must be shown on the display
bool ALARM_IsScreenVisible(void);

// True while at least one alarm event is running (sound and/or blinking)
bool ALARM_IsRunning(void);

// True while there are alarms on the screen that were not dismissed yet and none of
// them is running any more (sound silenced or over): the display must keep reminding
bool ALARM_HasPending(void);

// Seconds since power-up, the time base of AlarmEntry_t.time_s (counts in pager mode)
uint32_t ALARM_GetUptimeSeconds(void);

// Events shown on the alarm screen, oldest first
uint8_t ALARM_GetEventCount(void);
bool ALARM_GetEvent(uint8_t position, AlarmEntry_t *entry);

// History of dismissed alarms, newest first. Dismissing the alarm screen moves its events
// here; the oldest entries fall out when full. The newest ALARM_PERSIST_MAX alarms,
// including those not yet dismissed, are also kept in the EEPROM and come back after a
// power-up (without their time and without sound).
uint8_t ALARM_GetHistoryCount(void);
bool ALARM_GetHistory(uint8_t position, AlarmEntry_t *entry);

// Open the alarm screen to look at the history. False if the history is empty.
bool ALARM_ShowHistory(void);

// Delete the history of dismissed alarms (also in the EEPROM record). Alarms not yet
// dismissed stay. The alarm screen closes when nothing is left on it.
void ALARM_ClearHistory(void);

// Stop everything and clear the alarm screen
void ALARM_Stop(void);

// Poll the alarm engine (call every 10ms; audio is ticked separately)
void ALARM_Tick10ms(void);

// Is the channel audio opened for the alarm? True from the first alarm on (while no
// alarm tone plays) and for the post-alarm RX window (5 min) after the last alarm ended.
bool ALARM_IsPostAlarmRxActive(void);

#endif

// Alarm engine for pager mode (see alarm.h for the rules)

#include <stdbool.h>
#include <string.h>

#include "alarm.h"
#include "audio.h"
#include "driver/eeprom.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"

typedef struct {
	uint8_t     id;               // sequence index
	AlarmType_t type;
	uint16_t    ticks_remaining;  // 10 ms ticks
	bool        running;
	uint16_t    number;           // running alarm number 1..99
	uint32_t    time_s;           // seconds since power-up of the last trigger
	bool        restored;         // read back from the EEPROM, never ran in this power-up
} AlarmEvent_t;

#define NO_SOUND 0xFF

static AlarmEvent_t sEvents[ALARM_MAX_EVENTS];   // trigger order, oldest first
static uint8_t  sEventCount;
static uint8_t  sSoundId = NO_SOUND;             // event whose sound is playing
static bool     sListening;                      // sound paused for a listening window
static uint16_t sSoundTicks;                     // ticks of the current play or listen phase
static uint32_t sPostAlarmRxTicks;
static uint16_t sHoldoffTicks;                   // sound waits until no new sequence came for this long
static bool     sWaitForSquelch;                 // holdoff ends when the squelch has been closed for a moment
static uint8_t  sQuietTicks;                     // how long the squelch has been closed
static bool     sScreenVisible;
static AlarmEntry_t sHistory[ALARM_HISTORY_MAX]; // dismissed alarms, newest first
static uint8_t  sHistoryCount;
static uint16_t sNextNumber = 1;
static uint32_t sNowSeconds;
static uint8_t  sSecondTicks;

static void ToEntry(const AlarmEvent_t *event, AlarmEntry_t *out)
{
	out->id = event->id;
	out->number = event->number;
	out->time_s = event->time_s;
	out->restored = event->restored;
}

// ---------------------------------------------------------------- EEPROM record
//
// [0] magic, [1] number of entries, [2..3] CRC-16 of the entries (little endian),
// from [4] on two bytes per entry, newest first: sequence id (bit 7 = not dismissed yet)
// and alarm number. The unused rest is 0xFF.

#define PERSIST_MAGIC   0xA7
#define PERSIST_ENTRIES 4
#define PERSIST_UNACKED 0x80

_Static_assert(PERSIST_ENTRIES + 2 * ALARM_PERSIST_MAX <= ALARM_PERSIST_SIZE,
	"alarm record does not fit");
_Static_assert(ALARM_PERSIST_SIZE % 8 == 0, "alarm record must be whole EEPROM pages");

static uint16_t PersistCrc(const uint8_t *data, uint8_t length)
{
	uint16_t crc = 0xFFFF;
	while (length--) {
		crc ^= (uint16_t)*data++ << 8;
		for (uint8_t bit = 0; bit < 8; bit++) {
			crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

// EEPROM_WriteBuffer skips pages that did not change; a changed page costs 8 ms
static void PersistSave(void)
{
	uint8_t record[ALARM_PERSIST_SIZE];
	uint8_t count = 0;

	memset(record, 0xFF, sizeof(record));
	for (uint8_t i = sEventCount; i > 0 && count < ALARM_PERSIST_MAX; i--) {
		record[PERSIST_ENTRIES + 2 * count] = sEvents[i - 1].id | PERSIST_UNACKED;
		record[PERSIST_ENTRIES + 2 * count + 1] = (uint8_t)sEvents[i - 1].number;
		count++;
	}
	for (uint8_t i = 0; i < sHistoryCount && count < ALARM_PERSIST_MAX; i++) {
		record[PERSIST_ENTRIES + 2 * count] = sHistory[i].id;
		record[PERSIST_ENTRIES + 2 * count + 1] = (uint8_t)sHistory[i].number;
		count++;
	}

	const uint16_t crc = PersistCrc(record + PERSIST_ENTRIES, (uint8_t)(2 * count));
	record[0] = PERSIST_MAGIC;
	record[1] = count;
	record[2] = (uint8_t)crc;
	record[3] = (uint8_t)(crc >> 8);

	for (uint16_t offset = 0; offset < sizeof(record); offset += 8) {
		EEPROM_WriteBuffer(ALARM_PERSIST_ADDR + offset, record + offset);
	}
}

static void PersistLoad(void)
{
	uint8_t record[ALARM_PERSIST_SIZE];

	EEPROM_ReadBuffer(ALARM_PERSIST_ADDR, record, sizeof(record));
	const uint8_t count = record[1];
	if (record[0] != PERSIST_MAGIC || count == 0 || count > ALARM_PERSIST_MAX
		|| PersistCrc(record + PERSIST_ENTRIES, (uint8_t)(2 * count))
			!= (uint16_t)(record[2] | (record[3] << 8))) {
		return;
	}

	uint8_t unacked = 0;
	bool in_history = false;
	for (uint8_t i = 0; i < count; i++) {
		const uint8_t id = record[PERSIST_ENTRIES + 2 * i] & ~PERSIST_UNACKED;
		const uint8_t number = record[PERSIST_ENTRIES + 2 * i + 1];
		const bool pending = record[PERSIST_ENTRIES + 2 * i] & PERSIST_UNACKED;
		if (id >= PAGER_SEQUENCE_COUNT || number < 1 || number > 99
			|| (pending && in_history)) {
			return;   // damaged: start with an empty list
		}
		in_history |= !pending;
		unacked += pending;
	}

	// pending alarms back on the screen (oldest first), the others into the history
	for (uint8_t i = 0; i < count; i++) {
		const uint8_t id = record[PERSIST_ENTRIES + 2 * i] & ~PERSIST_UNACKED;
		const uint8_t number = record[PERSIST_ENTRIES + 2 * i + 1];
		if (i < unacked) {
			AlarmEvent_t *event = &sEvents[unacked - 1 - i];
			memset(event, 0, sizeof(*event));
			event->id = id;
			event->type = ALARM_TYPE_NONE;
			event->number = number;
			event->restored = true;
		} else {
			sHistory[i - unacked] = (AlarmEntry_t){ .id = id, .number = number, .restored = true };
		}
	}
	sEventCount = unacked;
	sHistoryCount = count - unacked;
	sScreenVisible = unacked > 0;

	const uint8_t newest = record[PERSIST_ENTRIES + 1];
	sNextNumber = newest >= 99 ? 1 : (uint16_t)(newest + 1);
}

static void PushHistory(const AlarmEvent_t *event)
{
	if (sHistoryCount < ALARM_HISTORY_MAX) {
		sHistoryCount++;
	}
	memmove(&sHistory[1], &sHistory[0], (sHistoryCount - 1) * sizeof(sHistory[0]));
	ToEntry(event, &sHistory[0]);
}

// Move an event that is over to the history and remove it from the screen list
static void RetireEvent(uint8_t index)
{
	PushHistory(&sEvents[index]);
	for (uint8_t i = index + 1; i < sEventCount; i++) {
		sEvents[i - 1] = sEvents[i];
	}
	sEventCount--;
}

static bool IsAudible(AlarmType_t type)
{
	return type <= ALARM_TYPE_SIREN_WAIL;
}

static AlarmEvent_t *FindEvent(uint8_t id)
{
	for (uint8_t i = 0; i < sEventCount; i++) {
		if (sEvents[i].id == id) {
			return &sEvents[i];
		}
	}
	return NULL;
}

static void StartSound(AlarmType_t alarm_type, uint16_t duration_ms)
{
	// duration 0 loops until AUDIO_Stop()
	switch (alarm_type) {
		case ALARM_TYPE_TONE_440:
			AUDIO_PlayBeepTone(440, duration_ms);
			break;
		case ALARM_TYPE_TONE_880:
			AUDIO_PlayBeepTone(880, duration_ms);
			break;
		case ALARM_TYPE_SIREN_WOOP:
			AUDIO_PlaySiren(0, duration_ms);  // woop pattern
			break;
		case ALARM_TYPE_SIREN_WAIL:
			AUDIO_PlaySiren(1, duration_ms);  // wail pattern
			break;
		default:
			break;
	}
}

// Playback priority, low to high: none, 440 Hz, 880 Hz, woop, wail
static uint8_t SoundRank(AlarmType_t type)
{
	return IsAudible(type) ? (uint8_t)(type + 1) : 0;
}

// Keep the playing sound if its event still runs; otherwise hand over to the running
// audible event with the highest priority (the oldest one on a tie) or stay silent.
static void UpdateSound(void)
{
	if (sSoundId != NO_SOUND) {
		const AlarmEvent_t *current = FindEvent(sSoundId);
		if (current && current->running) {
			return;
		}
		AUDIO_Stop();
		sSoundId = NO_SOUND;
		sListening = false;
	}

	const AlarmEvent_t *best = NULL;
	for (uint8_t i = 0; i < sEventCount; i++) {
		if (sEvents[i].running && IsAudible(sEvents[i].type)
			&& (!best || SoundRank(sEvents[i].type) > SoundRank(best->type))) {
			best = &sEvents[i];
		}
	}
	if (!best || sHoldoffTicks > 0 || RADIO_IsTransmitting()) {
		return;   // the receiver is deaf while a sound plays, so keep listening first
	}
	sSoundId = best->id;
	sSoundTicks = 0;
	StartSound(best->type, 0);   // looped, ended by the event timer
}

// A looped sound pauses for a listening window now and then (see alarm.h)
static void UpdateListening(void)
{
	if (sSoundId == NO_SOUND) {
		return;
	}
	sSoundTicks++;

	if (!sListening) {
		if (sSoundTicks >= ALARM_LISTEN_PLAY_MS / 10) {
			AUDIO_Stop();   // receiver and channel audio back on
			sListening = true;
			sSoundTicks = 0;
		}
		return;
	}

	// the window lasts at least its time and as long as a new sequence holds the sound off
	if (sSoundTicks >= ALARM_LISTEN_WINDOW_MS / 10 && sHoldoffTicks == 0
		&& !RADIO_IsTransmitting()) {
		const AlarmEvent_t *current = FindEvent(sSoundId);
		sListening = false;
		sSoundTicks = 0;
		if (current && current->running) {
			StartSound(current->type, 0);
		}
	}
}

void ALARM_Init(void)
{
	AUDIO_Init();
	ALARM_Stop();
	sHistoryCount = 0;
	PersistLoad();
}

void ALARM_Trigger(uint8_t id, AlarmType_t type, uint16_t duration_ms, uint32_t post_alarm_rx_ms)
{
	if (type >= ALARM_TYPE_COUNT) {
		return;
	}
	if (duration_ms == 0) {
		duration_ms = ALARM_DEFAULT_DURATION_MS;
	}
	const uint16_t ticks = duration_ms / 10;

	bool created = false;
	AlarmEvent_t *event = FindEvent(id);
	if (event && !event->running) {
		// the earlier alarm of this sequence is over: it becomes history, this is a new one
		RetireEvent((uint8_t)(event - sEvents));
		event = NULL;
	}
	if (!event) {
		if (sEventCount >= ALARM_MAX_EVENTS) {
			RetireEvent(0);
		}
		event = &sEvents[sEventCount++];
		created = true;
		event->id = id;
		event->restored = false;
		event->ticks_remaining = 0;
		event->number = sNextNumber;
		sNextNumber = sNextNumber >= 99 ? 1 : sNextNumber + 1;
	}
	event->time_s = sNowSeconds;

	if (event->ticks_remaining < ticks) {
		event->ticks_remaining = ticks;
	}
	event->type = type;
	event->running = true;

	sPostAlarmRxTicks = post_alarm_rx_ms / 10;
	sScreenVisible = true;
	sWaitForSquelch = gSettingsPager.alarm_start == ALARM_START_SQUELCH && gSettings.squelch != 0;
	sHoldoffTicks = (sWaitForSquelch ? ALARM_SQUELCH_MAX_WAIT_MS : ALARM_SOUND_HOLDOFF_MS) / 10;
	sQuietTicks = 0;

	UpdateSound();
	if (created) {
		PersistSave();
	}
}

void ALARM_NotifyToneActivity(void)
{
	if (sHoldoffTicks == 0 && !sListening) {
		return;   // nothing waits, and a playing sound cannot listen anyway
	}
	const uint16_t holdoff = (sWaitForSquelch ? ALARM_SQUELCH_MAX_WAIT_MS : ALARM_SOUND_HOLDOFF_MS) / 10;
	if (sHoldoffTicks < holdoff) {
		sHoldoffTicks = holdoff;
	}
	sQuietTicks = 0;
}

void ALARM_Preview(AlarmType_t alarm_type, uint16_t duration_ms)
{
	if (alarm_type >= ALARM_TYPE_COUNT || !IsAudible(alarm_type) || ALARM_IsRunning()) {
		return;
	}
	StartSound(alarm_type, duration_ms);
}

void ALARM_StopPreview(void)
{
	if (!ALARM_IsRunning()) {
		AUDIO_Stop();
	}
}

bool ALARM_IsRunning(void)
{
	for (uint8_t i = 0; i < sEventCount; i++) {
		if (sEvents[i].running) {
			return true;
		}
	}
	return false;
}

bool ALARM_HasPending(void)
{
	return sEventCount > 0 && !ALARM_IsRunning();
}

uint32_t ALARM_GetUptimeSeconds(void)
{
	return sNowSeconds;
}

bool ALARM_Silence(void)
{
	if (!ALARM_IsRunning()) {
		return false;
	}
	// silence everything, keep the message on screen
	sHoldoffTicks = 0;
	for (uint8_t i = 0; i < sEventCount; i++) {
		sEvents[i].running = false;
		sEvents[i].ticks_remaining = 0;
	}
	UpdateSound();
	return true;
}

void ALARM_Acknowledge(void)
{
	if (ALARM_Silence()) {
		return;
	}
	// Alarms already over: move them to the history, the oldest first so the
	// newest one ends up on top
	const bool had_events = sEventCount > 0;
	for (uint8_t i = 0; i < sEventCount; i++) {
		PushHistory(&sEvents[i]);
	}
	sEventCount = 0;
	sScreenVisible = false;
	if (had_events) {
		PersistSave();
	}
}

bool ALARM_IsScreenVisible(void)
{
	return sScreenVisible;
}

bool ALARM_ShowHistory(void)
{
	if (sHistoryCount == 0) {
		return false;
	}
	sScreenVisible = true;
	return true;
}

void ALARM_ClearHistory(void)
{
	sHistoryCount = 0;
	if (sEventCount == 0) {
		sScreenVisible = false;
	}
	PersistSave();
}

uint8_t ALARM_GetHistoryCount(void)
{
	return sHistoryCount;
}

bool ALARM_GetHistory(uint8_t position, AlarmEntry_t *entry)
{
	if (position >= sHistoryCount || !entry) {
		return false;
	}
	*entry = sHistory[position];
	return true;
}

uint8_t ALARM_GetEventCount(void)
{
	return sEventCount;
}

bool ALARM_GetEvent(uint8_t position, AlarmEntry_t *entry)
{
	if (position >= sEventCount || !entry) {
		return false;
	}
	ToEntry(&sEvents[position], entry);
	return true;
}

void ALARM_Stop(void)
{
	AUDIO_Stop();
	memset(sEvents, 0, sizeof(sEvents));
	sEventCount = 0;
	sSoundId = NO_SOUND;
	sListening = false;
	sHoldoffTicks = 0;
	sPostAlarmRxTicks = 0;
	sScreenVisible = false;
}

void ALARM_Tick10ms(void)
{
	if (++sSecondTicks >= 100) {
		sSecondTicks = 0;
		sNowSeconds++;
	}

	if (sHoldoffTicks > 0) {
		if (sWaitForSquelch) {
			if (RADIO_IsSquelchOpen()) {
				sQuietTicks = 0;
			} else if (++sQuietTicks >= ALARM_SQUELCH_QUIET_MS / 10) {
				sHoldoffTicks = 1;   // channel is free: the sound may start now
			}
		}
		sHoldoffTicks--;
	}

	for (uint8_t i = 0; i < sEventCount; i++) {
		if (!sEvents[i].running) {
			continue;
		}
		// the sound length counts from the moment the sound may start
		if (sHoldoffTicks > 0 && IsAudible(sEvents[i].type)) {
			continue;
		}
		if (sEvents[i].ticks_remaining > 0) {
			sEvents[i].ticks_remaining--;
		}
		if (sEvents[i].ticks_remaining == 0) {
			sEvents[i].running = false;
		}
	}

	UpdateListening();
	UpdateSound();

	if (!ALARM_IsRunning() && sPostAlarmRxTicks > 0) {
		sPostAlarmRxTicks--;
	}
}

bool ALARM_IsPostAlarmRxActive(void)
{
	// open from the first alarm on; the window only runs down once no alarm is running
	return sPostAlarmRxTicks > 0;
}

// Alarm management and state machine for pager mode

#include <string.h>
#include <stdbool.h>

#include "alarm.h"
#include "audio.h"
#include "board.h"

// Alarm state machine
typedef struct {
	AlarmState_t state;
	AlarmType_t current_type;
	uint32_t alarm_ticks_remaining;
	uint32_t post_alarm_rx_ticks;  // countdown for 5 min RX window
	bool is_acknowledged;
} AlarmStateMachine_t;

static AlarmStateMachine_t sAlarmState = {
	.state = ALARM_STATE_IDLE,
	.current_type = ALARM_TYPE_TONE_440,
	.alarm_ticks_remaining = 0,
	.post_alarm_rx_ticks = 0,
	.is_acknowledged = false,
};

// Default alarm configurations (can be overridden by settings)
static AlarmConfig_t sAlarmConfigs[ALARM_TYPE_COUNT] = {
	[ALARM_TYPE_TONE_440] = {
		.type = ALARM_TYPE_TONE_440,
		.duration_ms = 3000,
		.post_alarm_rx_ms = 300000,  // 5 minutes
		.loop = true,
	},
	[ALARM_TYPE_TONE_880] = {
		.type = ALARM_TYPE_TONE_880,
		.duration_ms = 3000,
		.post_alarm_rx_ms = 300000,
		.loop = true,
	},
	[ALARM_TYPE_SIREN_WOOP] = {
		.type = ALARM_TYPE_SIREN_WOOP,
		.duration_ms = 3000,
		.post_alarm_rx_ms = 300000,
		.loop = true,
	},
	[ALARM_TYPE_SIREN_WAIL] = {
		.type = ALARM_TYPE_SIREN_WAIL,
		.duration_ms = 3000,
		.post_alarm_rx_ms = 300000,
		.loop = true,
	},
};

void ALARM_Init(void)
{
	AUDIO_Init();
	memset(&sAlarmState, 0, sizeof(sAlarmState));
	sAlarmState.state = ALARM_STATE_IDLE;
}

void ALARM_Start(AlarmType_t alarm_type)
{
	if (alarm_type >= ALARM_TYPE_COUNT) {
		return;
	}

	AlarmConfig_t *config = &sAlarmConfigs[alarm_type];

	sAlarmState.current_type = alarm_type;
	sAlarmState.state = ALARM_STATE_ALARMING;
	sAlarmState.alarm_ticks_remaining = config->duration_ms / 10;  // convert ms to 10ms ticks
	sAlarmState.post_alarm_rx_ticks = (uint32_t)(config->post_alarm_rx_ms / 10);
	sAlarmState.is_acknowledged = false;

	// Start audio playback
	switch (alarm_type) {
		case ALARM_TYPE_TONE_440:
			AUDIO_PlayTone(440, config->duration_ms);
			break;
		case ALARM_TYPE_TONE_880:
			AUDIO_PlayTone(880, config->duration_ms);
			break;
		case ALARM_TYPE_SIREN_WOOP:
			AUDIO_PlaySiren(0, config->duration_ms);  // woop pattern
			break;
		case ALARM_TYPE_SIREN_WAIL:
			AUDIO_PlaySiren(1, config->duration_ms);  // wail pattern
			break;
		default:
			break;
	}

	// Could flash LED or other visual indication
	BOARD_SetBacklight(true);
}

void ALARM_Acknowledge(void)
{
	if (sAlarmState.state != ALARM_STATE_IDLE) {
		sAlarmState.is_acknowledged = true;
		AUDIO_Stop();
	}
}

void ALARM_Stop(void)
{
	AUDIO_Stop();
	sAlarmState.state = ALARM_STATE_IDLE;
	sAlarmState.alarm_ticks_remaining = 0;
	sAlarmState.post_alarm_rx_ticks = 0;
	sAlarmState.is_acknowledged = false;
}

void ALARM_Tick10ms(void)
{
	AUDIO_Tick10ms();

	switch (sAlarmState.state) {
		case ALARM_STATE_IDLE:
			break;

		case ALARM_STATE_ALARMING:
			if (sAlarmState.is_acknowledged || sAlarmState.alarm_ticks_remaining == 0) {
				// Transition to silenced state (but keep RX open)
				sAlarmState.state = ALARM_STATE_SILENCED;
				AUDIO_Stop();
			} else {
				sAlarmState.alarm_ticks_remaining--;
			}
			break;

		case ALARM_STATE_SILENCED:
			if (sAlarmState.post_alarm_rx_ticks > 0) {
				sAlarmState.post_alarm_rx_ticks--;
			} else {
				// Post-alarm RX window expired
				ALARM_Stop();
			}
			break;
	}
}

AlarmState_t ALARM_GetState(void)
{
	return sAlarmState.state;
}

AlarmType_t ALARM_GetCurrentType(void)
{
	return sAlarmState.current_type;
}

uint32_t ALARM_GetRemainingTicks(void)
{
	return sAlarmState.alarm_ticks_remaining;
}

void ALARM_SetConfig(AlarmType_t type, const AlarmConfig_t *config)
{
	if (type < ALARM_TYPE_COUNT && config) {
		memcpy(&sAlarmConfigs[type], config, sizeof(AlarmConfig_t));
	}
}

AlarmConfig_t ALARM_GetConfig(AlarmType_t type)
{
	if (type >= ALARM_TYPE_COUNT) {
		return sAlarmConfigs[0];  // return default
	}
	return sAlarmConfigs[type];
}

bool ALARM_IsPostAlarmRxActive(void)
{
	return sAlarmState.state == ALARM_STATE_SILENCED && sAlarmState.post_alarm_rx_ticks > 0;
}

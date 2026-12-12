#ifndef ALARM_H
#define ALARM_H

#include <stdbool.h>
#include <stdint.h>

// Alarm management and state machine for pager mode

typedef enum {
	ALARM_TYPE_TONE_440,     // 440 Hz beep
	ALARM_TYPE_TONE_880,     // 880 Hz beep
	ALARM_TYPE_SIREN_WOOP,   // Woop-woop siren tone
	ALARM_TYPE_SIREN_WAIL,   // Continuous wail siren
	ALARM_TYPE_CUSTOM_1,     // Custom audio (expandable)
	ALARM_TYPE_CUSTOM_2,
	ALARM_TYPE_COUNT
} AlarmType_t;

typedef enum {
	ALARM_STATE_IDLE,        // No alarm active
	ALARM_STATE_ALARMING,    // Alarm is sounding
	ALARM_STATE_SILENCED,    // Alarm silenced (waiting for timeout or manual reset)
} AlarmState_t;

// Alarm parameters (can be customized via settings menu)
typedef struct {
	AlarmType_t type;
	uint16_t    duration_ms;     // how long to play alarm (until quitted or timeout)
	uint32_t    post_alarm_rx_ms; // 5 min = 300000 ms, time to keep RX open after alarm
	bool        loop;            // loop the alarm sound or play once
} AlarmConfig_t;

// Initialize alarm system
void ALARM_Init(void);

// Start an alarm with the given type
void ALARM_Start(AlarmType_t alarm_type);

// Acknowledge/silence the current alarm
void ALARM_Acknowledge(void);

// Stop the current alarm completely
void ALARM_Stop(void);

// Poll the alarm system (call every 10ms)
void ALARM_Tick10ms(void);

// Get current alarm state
AlarmState_t ALARM_GetState(void);

// Get current alarm type (if any)
AlarmType_t ALARM_GetCurrentType(void);

// Get remaining time until alarm auto-stops (in 10ms ticks)
uint32_t ALARM_GetRemainingTicks(void);

// Set the alarm configuration for a specific type
void ALARM_SetConfig(AlarmType_t type, const AlarmConfig_t *config);

// Get current alarm configuration
AlarmConfig_t ALARM_GetConfig(AlarmType_t type);

// Is the radio in post-alarm reception mode? (5 min RX window)
bool ALARM_IsPostAlarmRxActive(void);

#endif

#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

void     BATTERY_Init(void);      // read calibration, take initial samples
void     BATTERY_Sample(void);    // call every 500 ms
uint16_t BATTERY_Get10mV(void);   // averaged battery voltage, 10 mV units (784 = 7.84 V)

uint16_t BATTERY_GetCurrentRaw(void);  // averaged ADC reading of the charging current (for the threshold)
bool     BATTERY_IsCharging(void);  // charging current present (threshold of the stock firmware)

#endif

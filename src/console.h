#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdint.h>

// Line-based debug console on the programming cable (38400 8N1).
// Numbers are hex unless noted. Commands (one per line):
//
//   r RR          read BK4819 register        -> "R RR VVVV"
//   w RR VVVV     write BK4819 register       -> "W RR VVVV"
//   d N           read N words from the FSK FIFO (reg 5F) now -> "D wwww ..."
//   p N           words to read automatically on each FIFO-almost-full
//                 interrupt (default 4, 0 = don't read)            -> "P N"
//   t FREQ        tune; FREQ is DECIMAL in 10 Hz units             -> "T FREQ"
//   v             version                                          -> "V ..."
//
// Asynchronous events:
//   I SSSS        BK4819 interrupt status (reg 02) for every interrupt
//   D wwww ...    FIFO words read automatically after FIFO-almost-full
//
// Errors are reported as "E <reason>".

void CONSOLE_Poll(void);                      // call from the main loop
void CONSOLE_OnRadioInterrupt(uint16_t status);

#endif

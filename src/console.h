#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

// Line-based debug console on the programming cable (38400 8N1).
// Numbers are hex unless noted. Commands (one per line):
//
//   r RR          read BK4819 register        -> "R RR VVVV"
//   w RR VVVV     write BK4819 register       -> "W RR VVVV"
//   d N           read N words from the FSK FIFO (reg 5F) now -> "D wwww ..."
//   p N           words to read automatically on each FIFO-almost-full
//                 interrupt (default 4, 0 = don't read)            -> "P N"
//   v             version                                          -> "V ..."
//   e 0|1         switch the asynchronous events below off/on      -> "S N"
//                 (off after every power-up)
//
// Asynchronous events (only after "e 1"):
//   I SSSS Cx A/X BK4819 interrupt; C is symbol index, A accepted, X RSSI-filtered
//   D wwww ...    FIFO words read automatically after FIFO-almost-full
//
// Errors are reported as "E <reason>".

void CONSOLE_Poll(void);                      // call from the main loop
void CONSOLE_OnRadioInterrupt(uint16_t status, uint8_t tone_code, bool decode_allowed);

#endif

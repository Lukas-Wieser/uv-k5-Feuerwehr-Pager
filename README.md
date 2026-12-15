# Feuerwehr ZVEI Pager Firmware - Developer README

**Status:** ✅ **Core firmware compiles and links successfully**

This is a Feuerwehr (German fire department) alarm pager firmware for the Quansheng UV-K5 radio, based on the minimal UV-K5 firmware. The system detects ZVEI 5-tone sequences and triggers an alarm with configurable parameters.

## Quick Start

### Build Firmware

```bash
python3 build.py
```

Output:
- `build/uv-k5-pager.bin` - Firmware binary for flashing to UV-K5
- `build/uv-k5-pager.elf` - Debug symbols for analysis
- `build/uv-k5-pager.map` - Linker map file

### Flash to Hardware

(Requires UV-K5 programming cable and appropriate flasher tool)

```bash
# Example using uvflash or similar tool
uvflash write build/uv-k5-pager.bin
```

---

## Project Structure

```
uv-k5-Feuerwehr-Pager/
├── src/                    # Main firmware source
│   ├── app.c               # Central application state machine
│   ├── main.c              # Entry point, initialization
│   ├── alarm.c/.h          # Multi-event alarm engine (blinking, tones, 5-min RX window)
│   ├── zvei.c/.h           # ZVEI 5-tone detector
│   ├── audio.c/.h          # Audio output via BK4819
│   ├── settings_pager.c/.h # Pager-specific EEPROM settings
│   ├── menu_pager.c/.h     # Admin menu system (PIN-protected)
│   ├── version.h           # Version identifiers
│   └── ...                 # Other app logic, fonts, graphics, etc.
│
├── driver/                 # Hardware driver layer
│   ├── bk4819.c/.h         # Radio transceiver IC
│   ├── bk4819-regs.h       # Register definitions
│   ├── systick.c/.h        # System timer (10ms tick)
│   └── ...                 # Other drivers (GPIO, I2C, SPI, UART, etc.)
│
├── bsp/                    # Board Support Package
│   └── dp32g030/           # DP32G030 MCU peripherals
│
├── build.py                # Windows-compatible build script
├── Makefile                # Traditional build (may require GNU make)
├── firmware.ld             # ARM Cortex-M0 linker script
├── ZVEI_5TON_EINSTELLUNG.md    # Configuring the 5-tone sequences
└── README.md               # This file
```

---

## Hardware & Constraints

- **MCU:** DP32G030 (ARM Cortex-M0 @ 24 MHz)
- **Radio IC:** BK4819 (RF transceiver, 18-630 MHz / 840-1300 MHz)
- **Memory:** ~32-64 KB Flash, ~8 KB RAM
- **Display:** ST7565 128x64 LCD
- **Audio:** BK4819 integrated audio DAC
- **Firmware Size:** ~15 KB (highly optimized)
- **Compiler:** arm-none-eabi-gcc with `-Oz` (size optimization)

---

## Operational Modes

### Pager-Mode (Default, Silent)
1. Radio waits for ZVEI 5-tone sequence
2. Upon a recognized tone sequence (any of up to 16 stored sequences):
   - The alarm screen lists the names of all detected sequences, one per line (newest at the bottom)
   - The sequence's alarm type plays for its configured duration (5–60 s) and the screen blinks while the alarm runs; type **None** is silent but still blinks
   - A silent alarm never interrupts a loud one; a loud alarm that follows a silent one starts immediately
   - EXIT or PTT silences the alarm and stops blinking (the alarm screen stays). Only EXIT closes the alarm screen (if the alarm ran its full length, the first EXIT closes it)
    - The receiver cannot listen while a tone plays, so an audible alarm starts only after 7 s without a further matching 5-tone sequence (screen and blinking start at once; each new sequence restarts the 7 s; the alarm duration counts from the start of the sound)
    - UP/DOWN scroll through the alarm list: current alarms (newest first, numbered "01. Name"), a separator line, then the last 16 dismissed alarms; another separator line marks every gap of more than 15 minutes between two alarms. A short press of MENU on the home screen reopens this history. The header shows the age of the top entry ("12m ago"). The newest 16 alarms are also stored in the EEPROM (0x1BD0-0x1BFF) and come back after a power-up, without time ("earlier") and without sound; alarms that were not dismissed show up again on the alarm screen. When several sequences were detected, the alarm type with the highest priority plays (low to high: None, 440 Hz, 880 Hz, Woop, Wail)
    - A silenced alarm that is still on the screen flashes the red LED briefly every 2 s until EXIT dismisses it
    - A long alarm sound pauses for a 1.5 s listening window every 6 s (`ALARM_LISTEN_*` in `src/alarm.h`), so further sequences are not missed while the siren plays; the channel audio is open in the window
   - After the alarm: 5-minute RX window opens (audio enabled, if enabled in the settings)
3. Returns to silent monitoring

### Pager+Radio (Listening)
- Normal receive audio follows the squelch setting
- ZVEI detection still active in background
- Adjust squelch with the two side keys below PTT (upper increases, lower decreases; SQ0 opens audio continuously)

### Quick Mode Switch
A short press of **\*** on the home screen cycles through the three modes Pager-Mode, Pager+Radio and Radio-Mode (stored); the current mode is always shown in the second to last line of the home screen. Number keys type a channel number (1-200, applied after the third digit or a short pause, EXIT cancels); the channel number is shown at the top right. The settings menu (long press MENU) is a scrollable list: UP/DOWN selects (dark bar), MENU opens, or press the item number directly.

### Key Lock and Transmit Mode
- **Key lock:** a long press of **F** (the `#` key) locks all keys including PTT (`LOCK` on the home screen); another long press unlocks. While locked, EXIT and PTT can still silence a running alarm (but not close the alarm screen).
- **FM radio:** a short press of **F** on the home screen opens the broadcast FM radio (BK1080, 87.5-108 MHz); a short **F** closes it again (**EXIT** only cancels an entry or closes the list; a long **F** still locks the keys). Type a frequency with the number keys (`899` = 89.9 MHz, `1017` = 101.7 MHz), step in 100 kHz with UP/DOWN (hold = fast), **\*** seeks in the direction of the last UP/DOWN key (shown at the bottom). Holding **MENU** stores or deletes the current frequency (a stored station shows its number `Mxx` at the top right; 20 stations in the same EEPROM place as the stock firmware, 0x0E40). A short **MENU** opens the station list: UP/DOWN select and tune (UP = one up the list), holding MENU deletes the marked station, MENU or EXIT close the list, F closes the radio. The pager keeps listening on its channel the whole time: an alarm ends the FM radio and sounds as usual. PTT and transmitting are off while the radio plays, and the RX power save pauses. Untested on hardware.
- **Transmit mode:** the firmware receives only, unless you switch the transmit mode on. Hold **\*** (long press) and press **PTT** while still holding it, then enter the transmit PIN (default `0000`, change it with menu item **8 - TX PIN**). The home screen shows `TX-ON`, and PTT now transmits while held instead of opening the monitor; the same gesture switches the mode off again. The mode is never stored and is off after every restart. Switching it on also changes the pager mode from Standard to Listening (not stored either).
- Transmitting: FM with the transmit settings of the CHIRP memory: frequency plus/minus offset (CHIRP duplex), CTCSS tone, power Low/Mid/High, bandwidth. The PA bias comes from the radio's own calibration (no calibration, no transmission); at most 60 s at a time. Only 136-174 MHz and 400-470 MHz are allowed, and DCS tones, reversed frequencies and AM channels are not transmitted; PTT shows a message instead. A running alarm sound blocks transmitting (PTT silences the alarm first).
- **Untested on hardware.** The register sequences follow the original firmware, but nothing here could be tried on a radio. Check the output with suitable equipment, and use it only where you are allowed to transmit.

### Admin Mode (via Long-press MENU)
- PIN-protected configuration menu
- Default PIN: `1234` (**change it in the menu before real use** - the default is public)
- Select pager mode and edit up to 16 five-tone sequences (name, code, alarm type, duration)
- Select an available radio channel; frequency and step cannot be changed from the home screen
- Channel names, frequencies, modulation and bandwidth are programmed with CHIRP (see [CHIRP instructions](tools/chirp/README.md)); the home screen shows the modulation and bandwidth of the selected channel

No channels are hard-coded. The programmed codeplug (EEPROM 0x0000–0x1CFF) is never touched by a firmware update, so all channels are kept. On the first start the first programmed channel is selected.

The 5-tone sequences, mode, post-alarm reception and alarm start can also be edited in CHIRP (Settings tab of the `UV-K5 Feuerwehr Pager` module, see `tools/chirp/README.md`); they are uploaded together with the channels.

---

## Key Features

✅ **Modular Architecture**
- Separate concerns: alarm FSM, ZVEI detector, audio, settings, menu
- Easy to modify individual components
- Clean interfaces between modules

✅ **Hardware Integration**
- Uses BK4819 built-in audio (no extra components needed)
- Minimal board changes required
- Leverages existing UV-K5 hardware

✅ **Safety & Configuration**
- 4-digit admin PIN protects settings from tampering
- Up to 16 configurable ZVEI sequences with individual name, alarm type and duration
- Persistent EEPROM storage
- Magic number validation for settings

✅ **Timing Precision**
- 10ms system tick as basic timing unit
- Alarm duration per sequence (5–60 s)
- 5-minute post-alarm RX window (the channel audio opens with the first alarm and stays open for 5 minutes after the last one)
- Sub-millisecond frame timing available via systick

✅ **Code Quality**
- Warnings treated as errors (`-Werror`)
- Size-optimized (`-Oz`)
- No floating-point (embedded constraint)
- Minimal memory allocations

---

## Implementation Status

### ✅ Completed
- Core firmware architecture
- Modular subsystems (alarm, settings, menu, audio interface)
- EEPROM-based settings persistence
- Admin menu framework
- Application state machine integration
- Build system (Python + make)

### ⚠️ Hardware Validation Required
- Verify ZVEI detection and alarm behavior with real 5-tone sequences on a UV-K5.
- Test alarm acknowledgement, the 30-second timeout, and the 5-minute receive window.
- Test CHIRP download/upload and channel selection on the radio.
- Confirm the MENU long-press and PIN-protected settings flow on hardware.

---

## Development Guide

### Adding a New Feature

1. **Create header file** (`src/my_feature.h`)
   - Define public interface (function signatures, types)
   - Use clear, descriptive names

2. **Create implementation** (`src/my_feature.c`)
   - Implement functions declared in header
   - Use static variables for internal state
   - Avoid global state if possible

3. **Integrate into app.c**
   - Add initialization in main() or APP_Init()
   - Add tick handler in APP_Tick10ms() if needed
   - Handle user input (keys, menu) if applicable

4. **Update Makefile**
   - Add `src/my_feature.c` to SRCS list

5. **Test & verify**
   - Ensure it compiles with `python3 build.py`
   - Check firmware size hasn't grown excessively
   - Test on hardware

### Debugging

**Console Output:**
```c
// In any source file:
#include "driver/uart.h"
UART_SendString("Debug message\n");
```

**GDB Debugging:**
```bash
arm-none-eabi-gdb build/uv-k5-pager.elf
```

**Memory Profiling:**
Check `build/uv-k5-pager.map` for symbol sizes and memory layout.

### Performance Tuning

**Measure Execution Time:**
```c
uint32_t start = SysTick_GetTicks();
// ... code to measure ...
uint32_t elapsed = SysTick_GetTicks() - start;
// elapsed is in milliseconds
```

**Profile CPU Load:**
- 10ms tick window (100 Hz)
- Code must complete before next tick
- If code takes >9ms, increase timing margins

---

## ZVEI 5-Tone Frequencies & Timing

**Digit-to-tone mapping (Hz):**

| Digit | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | R |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Hz | 2400 | 1060 | 1160 | 1270 | 1400 | 1530 | 1670 | 1830 | 2000 | 2200 | 2600 |

**Timing (Funkgateway-Friedrichsfelde generator):**
- Each tone lasts about 70 ms; one five-tone ID is about 350 ms.
- Repeated IDs are separated by about 600 ms of silence; IDs are usually sent twice.
- Tone timing is decoded by the BK4819; firmware software does not apply a separate duration filter.

**Tolerance:**
- Frequency: ±2% (default, configurable)
- Symbols below -97 dBm or the configured squelch-open threshold are ignored to suppress noise hits.

---

## Configuration

### Admin Menu (Long-press MENU Button)

1. **Enter PIN** (default: 1234) using the number keys.
2. **Main Menu**
   - **1 - Mode:** Radio-Mode (no pager) / Pager-Mode / Pager+Radio (`0`/`1`/`2` or UP/DOWN)
   - **2 - Sequences:** List of 16 sequences (`NN*CODE NAME`, `*` = active). UP/DOWN moves, MENU opens the editor with the fields:
     - **Name:** up to 14 characters (stored upper case: A-Z, 0-9, space and common punctuation), multi-tap entry (digit keys), UP/DOWN moves the cursor, `*` deletes, MENU saves, EXIT discards
     - **Code:** five characters 0–9 or `*` = R (repeat); DOWN = backspace. Repeated digits can be entered as such (`10112`): like the sender, the firmware expects the second of two equal digits as the R tone (`101R2`)
     - **Alarm:** UP/DOWN switches the type (440 Hz and 880 Hz as beeps, 0.5 s on / 0.5 s off; Woop, Wail, None) and plays a preview; MENU replays it
     - **Time:** maximum alarm duration 5/10/15/30/45/60 s with UP/DOWN (EXIT always stops the alarm earlier)
     - **Active:** switches the sequence on/off (needs a complete code)
   - **3 - Channel:** Browse programmed channels with UP/DOWN (frequency, modulation and bandwidth are shown); press MENU to select
   - **4 - PIN:** Enable/change the admin PIN (`1`, then 4 digits) or disable it (`0`); UP/DOWN toggles ON/OFF (ON asks for a new PIN)
   - **5 - Alarm start:** UP/DOWN switches between *Squelch closed* (default: the loud alarm starts once the squelch has been closed for 1 s, i.e. nobody is talking on the channel; needs squelch level > 0; starts after 60 s at the latest) and *After 7s quiet* (starts after 7 s without a further sequence)
   - **6 - UP/DN channel:** UP/DOWN switches whether the UP/DOWN keys change the channel on the home screen (default: off)
   - **7 - RX power save:** *experimental, untested on hardware*, default off. With the display dark in Pager-Mode the BK4819 sleeps 200 ms and listens 80 ms; a carrier above -97 dBm keeps it awake until it has been gone for 2 s. A transmission that starts during a sleep phase loses at most its first ~250 ms, so the usual second ID is still received, but a sequence that is sent only once and starts right with the tones can be missed. Test with your own alarm before relying on it
   - **8 - TX PIN:** enter a new four-digit transmit PIN (default `0000`); DOWN deletes the last digit
   - **9 - Display light:** how long the display light stays on after the last key press: 5, 10 (default), 20, 30, 60 s or always on (always on prevents the RX power save)
   - **10 - Battery** (keys `1` `0`): status line shows the battery as volts (default) or as a symbol. The symbol covers 6.4 V (empty) to 8.2 V (full). There is no charging indication, the radio gives no readable charge state
   - **11 - Pager volume** (keys `1` `1`; typing `1` waits for the next key): lowers the pager channel and the alarm tones (0 to -24 dB in 8 steps, default 5 of 8 bars = -9 dB, a tone confirms each step) so the volume knob can stay higher for the FM radio, which is quieter at the same knob position. UP = louder, DOWN = quieter
   - **EXIT:** Return to the home screen

Program channel frequencies and names in CHIRP using the firmware module in
`tools/chirp/`. The selected channel name appears prominently on the home screen.
The status bar shows modulation (`NFM` narrow, `WFM` wide, `AM`), the squelch level, the battery and the channel number. The squelch level (`SQn`) follows the modulation at the top left and is also shown briefly as `SQUELCH n` when you change it with the side keys. Holding UP/DOWN on the home screen scrolls quickly through the channels.
The modulation and bandwidth stored in the channel are applied to the receiver.

### EEPROM Layout

```
Address     Size    Purpose
0x0000      0x1D00  CHIRP channel memories and radio configuration
0x1D00      16B     Pager radio settings
0x1D10      0xF0    Pager settings, layout v2 (mode, PIN, 16 sequences); v1 is migrated automatically
0x1E00      512B    Factory calibration (read-only)
```

---

## Build Configuration

### Compiler Flags
```
-mcpu=cortex-m0        # ARM Cortex-M0 processor
-mthumb                # Thumb-2 instruction set (compact)
-std=c2x               # C23 standard
-Oz                    # Optimize for size
-Wall -Wextra -Werror  # Strict warnings
-fshort-enums          # Minimize enum size
-fno-delete-null-pointer-checks  # Preserve NULL checks
```

### Optimization Notes
- `-Oz` (size) preferred over `-O2` (speed) due to embedded constraints
- No LTO (link-time optimization) due to complexity
- Aggressive dead-code elimination via `--gc-sections`
- Size limit: Keep binary under 20 KB if possible

---

## Testing Checklist

Before deploying to hardware:

- [ ] Code compiles with zero warnings (`python3 build.py`)
- [ ] Firmware size is reasonable (~15 KB)
- [ ] All functions have proper error handling
- [ ] No memory leaks (static allocation only)
- [ ] 10ms tick timing is maintained
- [ ] EEPROM read/write works (if applicable)
- [ ] Menu navigation responds to keys
- [ ] Alarm sounds when triggered
- [ ] EXIT acknowledges alarm
- [ ] 5-min RX window activates after alarm

---

## Troubleshooting

### Build Fails with "undeclared identifier"
- Check include files are present in `src/`
- Verify `Makefile` lists all source files
- Run `python3 build.py` directly to see full error

### Firmware Size Too Large
- Review recent changes for new global arrays
- Check for unreachable code (remove it)
- Use `arm-none-eabi-nm -S build/uv-k5-pager.elf | sort -k2 -rn` to find large symbols

### CPU Exceeds 10ms Tick Time
- Profile with SysTick_GetTicks()
- Move heavy computation out of APP_Tick10ms()
- Consider running expensive tasks every Nth tick (e.g., every 100ms)

### EEPROM Corruption
- Check EEPROM address ranges don't overlap
- Verify write operations use correct API (see `src/eeprom.h`)
- Reset with factory defaults (depends on hardware support)

---

## References & Resources

- **BK4819 Datasheet:** Needed for audio synthesis details
- **DP32G030 Datasheet:** MCU specs (timers, GPIO, interrupts)
- **ARM Cortex-M0 Manual:** Instruction set, memory model
- **ZVEI Standard:** https://de.wikipedia.org/wiki/ZVEI (German pager system)
- **UV-K5 Custom Firmware:** https://github.com/armel/uv-k1-k5v3-firmware-custom

---

## Contributing

Contributions welcome! Please:

1. Follow the code style (K&R braces, 4-space indents, minimal comments)
2. Ensure code compiles with no warnings
3. Add tests for new features
4. Document public interfaces in headers
5. Keep memory usage minimal

---

## License

This project is based on the minimal UV-K5 firmware, which extends the Dual Tachyon custom firmware. See LICENSE file for details.

---

## Support

For issues or questions:

1. See ZVEI_5TON_EINSTELLUNG.md and tools/chirp/README.md for configuration
2. Review existing code comments for context
3. Test on actual hardware with known ZVEI sequences

---

**Last Updated:** 2026-12-12
**Firmware Version:** 1.0.0 (alpha)
**Binary Size:** 16,444 bytes
**Status:** ✅ **Compiles & Links Successfully - Ready for Hardware Testing**

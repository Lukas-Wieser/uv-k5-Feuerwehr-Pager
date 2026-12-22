# ZVEI Pager Firmware

This is a ZVEI alarm pager firmware for the Quansheng UV-K5 radio, based on the minimal UV-K5 firmware. The system detects ZVEI 5-tone sequences and triggers an alarm with configurable parameters.

## Screenshots

Taken from the [UV-K5 emulator](https://github.com/Lukas-Wieser/uv-k5-Emulator) running the unmodified firmware image (dual watch on, two example sequences).

| Home screen | Settings menu | Alarm |
|---|---|---|
| ![Home screen with two channels](docs/home.png) | ![Settings menu](docs/menu.png) | ![Alarm display after sequence 30112](docs/alarm.png) |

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
│   ├── fm.c/.h             # FM broadcast radio (BK1080)
│   ├── radio.c/.h          # Receiver, squelch, transmit
│   ├── settings_pager.c/.h # Pager-specific EEPROM settings
│   ├── menu_pager.c/.h     # Settings menu with admin submenu (PIN-protected)
│   ├── channel.c/.h        # Channel memories (CHIRP layout)
│   ├── channel_edit.c/.h   # On-device channel editor
│   ├── version.h           # Version identifiers
│   └── ...                 # Other app logic, fonts, graphics, etc.
│
├── driver/                 # Hardware driver layer
│   ├── bk4819.c/.h         # Radio transceiver IC
│   ├── bk1080.c/.h         # FM broadcast receiver IC
│   ├── bk4819-regs.h       # Register definitions
│   ├── systick.c/.h        # System timer (10ms tick)
│   └── ...                 # Other drivers (GPIO, I2C, SPI, UART, etc.)
│
├── bsp/                    # Board Support Package
│   └── dp32g030/           # DP32G030 MCU peripherals
│
├── build.py                # Windows-compatible build script (new source files go in here and in the Makefile)
├── Makefile                # Traditional build (may require GNU make)
├── firmware.ld             # ARM Cortex-M0 linker script
├── ZVEI_5TON_EINSTELLUNG.md    # Configuring the 5-tone sequences
└── README.md               # This file
```

---

## Hardware & Constraints

- **MCU:** DP32G030 (ARM Cortex-M0 @ 24 MHz)
- **Radio IC:** BK4819 (RF transceiver, 18-630 MHz / 840-1300 MHz), BK1080 (FM broadcast)
- **Memory:** 60 KB Flash for the application, 16 KB RAM
- **Display:** ST7565 128x64 LCD
- **Audio:** BK4819 integrated audio DAC
- **Firmware Size:** ~37.6 KB flash, ~2.5 KB RAM
- **Compiler:** arm-none-eabi-gcc with `-Oz` (size optimization)

---

## Operation

### Modes
A short press of **\*** cycles through the three modes (stored; can be switched off with admin item 6 *Mode switching*, then the mode line is hidden too). The current mode is shown in the second to last line of the home screen.

| Mode | What it does |
|---|---|
| **Pager-Mode** (default) | Silent. Waits for ZVEI 5-tone sequences; a match raises the alarm, afterwards the channel audio stays open for 5 minutes. |
| **Radio-Mode** | Plain receiver, the pager function is off. |
| **Pager+Radio** | Like Pager-Mode, but the channel audio follows the squelch all the time. |

### ZVEI 5-tone detection and sequences
The core function: the BK4819 decodes the tones in hardware, the firmware checks the symbol stream against your stored sequences. A fire brigade is alerted by a five-tone code (ZVEI-1 tones, about 70 ms each, usually sent twice).

- **Sequences:** 16 slots, each with a name (14 characters), a 5-character code, an alarm type and a duration. Only *active* slots with a complete code are matched. Edit them in the admin menu (item 2) or in CHIRP.
- **Code entry:** digits `0`-`9`, `*` = `R` (repeat tone, 2600 Hz). A digit that repeats directly is sent as R, so enter the code as announced (`30112`); the firmware compares it as `301R2`.
- **Detection:** a sequence matches when five symbols arrive in a row with 30-150 ms between symbols and at most 450 ms in total, and the signal is stronger than -97 dBm (weaker noise hits are ignored). Both sends of a doubled sequence are detected; several sequences in one alarm are all listed.
- **When:** in *Pager-Mode* and *Pager+Radio*, on the selected channel. *Radio-Mode* does not decode.
- **Alarm per sequence:** type (440 Hz beeps, 880 Hz beeps, Woop, Wail, None = silent but blinking) and duration (5-60 s). With several matches the type with the highest priority plays.

Details and the exact editor keys: [ZVEI_5TON_EINSTELLUNG.md](ZVEI_5TON_EINSTELLUNG.md) (German).

### Home screen
- Top row: modulation (`NFM`, `WFM`, `AM`) and squelch level at the left, battery and channel number at the right.
- **Channel lines:** `CH: NAME` (name in large letters, `TX` at the right while transmit mode is on), below it `Freq: 446.00625 MHz`. With dual watch the second line becomes the dual watch channel (`CH1: NAME` / `CH2: NAME`); the line the receiver holds while audio is open is inverted.
- **Number keys** type a channel number (1-200); it is applied after the third digit or a short pause, EXIT cancels. **UP/DOWN** change the channel (hold = fast). Both only if "Lock channel" is off. The side keys change the squelch (`SQ0` = open).
- **MENU** short: alarm list. **MENU** long: settings menu (PIN, default `1234`, change it before real use).
- **F** short: FM radio. **F** long: key lock (padlock symbol on the status line). EXIT and PTT still silence an alarm while locked.

### Alarm
- The alarm screen lists the detected sequences with their names; the screen blinks while the sound plays. The sound depends on the sequence (440/880 Hz beeps, Woop, Wail, None) and lasts 5-60 s.
- The loud alarm starts after the squelch has been closed for 1 s (nobody talking), or after 7 s without a further sequence (setting *Alarm Delay*). Further sequences are still detected during the sound (1.5 s listening window every 6 s).
- EXIT or PTT silences the alarm, EXIT closes the screen (on release). Holding EXIT asks "Delete alarm history?" (MENU = yes, EXIT = no). UP/DOWN scroll the list (current alarms, then the last 16 dismissed ones, a line marks gaps over 15 minutes).
- The newest 16 alarms survive a restart (EEPROM 0x1BD0-0x1BFF). The red LED flashes every 2 s while an alarm is not dismissed.

### FM radio
Opens with a short **F** (BK1080, 87.5-108 MHz) and closes with **F**. Number keys type a frequency (`899`, `1017`), UP/DOWN step 100 kHz, **\*** seeks in the direction of the last UP/DOWN key. **MENU** long stores or deletes a station (20, EEPROM 0x0E40 like the stock firmware), **MENU** short opens the station list. The pager keeps listening: an alarm ends the FM radio. No transmitting while it plays.

### Transmit mode
Off after every start. Hold **\*** and press **PTT**, then enter the transmit PIN (default `0000`) to switch it on (`TX-ON` next to the frequency, `TX` right-aligned beside the CH1 name with dual watch); the same gesture switches it off. PTT then transmits with the settings of the CHIRP channel (offset, CTCSS, power), only on 136-174 and 400-470 MHz, at most 60 s. DCS, reversed and AM channels are refused. Switching it on changes Pager-Mode to Pager+Radio (not stored).

**Untested on hardware:** transmit mode, FM radio, RX power save, dual watch. Use transmitting only where you are allowed to.

### Channels
No channel is hard-coded. Channels come from CHIRP ([instructions](tools/chirp/README.md)) or from the channel editor in the settings menu (admin menu, item 3); the 5-tone sequences and the settings below can be edited there too. A firmware update never touches the channels (EEPROM 0x0000-0x1CFF).

---

## Key Features
- Up to 16 ZVEI sequences with name, alarm type and duration; hardware 5-tone decoder of the BK4819
- Persistent alarm list, listening windows during the alarm, red LED reminder
- Three modes, FM radio, key lock, PIN-protected transmit mode, per-channel transmit settings
- Settings in the EEPROM with magic number validation, 4-digit admin PIN

## Status
Everything compiles and was checked in simulation; the radio functions are being tested on a real UV-K5. Not yet implemented: watchdog.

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

### Settings Menu (long press MENU)

The menu opens without a PIN: UP/DOWN select (wraps around), MENU opens, or type the item number. EXIT leaves.

| # | Item | Notes |
|---|---|---|
| 1 | Alarm Delay | *Squelch closed* (default) or *After 7s quiet* |
| 2 | Display time | 5 / 10 (default) / 20 / 30 / 60 s or always on |
| 3 | Battery | Volts or symbol (no charging indication, the radio has no readable charge state) |
| 4 | Pager volume | Lowers pager channel and alarm tones by 0 to -24 dB (default 5 of 8 bars), so the knob can stay higher for the FM radio |
| 5 | Admin settings | Asks for the admin PIN (default `1234`, if enabled), then opens the admin menu |

Admin menu:

| # | Item | Notes |
|---|---|---|
| 1 | Mode | Radio-Mode / Pager-Mode / Pager+Radio |
| 2 | Sequences | 16 slots: name (14 characters, multi-tap), code (5 characters 0-9 or `*` = R), alarm type (with preview), duration, active. Repeated digits are entered as such (`10112`), the firmware expects the second one as R tone (`101R2`). |
| 3 | Channels | **1 Primary**: UP/DOWN (hold = fast) or number choose a memory, `*` uses it as the active channel, MENU creates/edits it: name, frequency, FM/AM, width, TX shift and offset, power, CTCSS (keys `1` `2`), ZVEI on/off for this channel; Delete is the last field. **2 Secondary**: same list plus an `OFF` entry in front; `*` makes the memory the dual watch channel (receiver alternates between both while quiet, works with RX power save; untested). A channel with ZVEI off is not visited in Pager-Mode if the other one is enough |
| 4 | PIN | Admin PIN on/off/new |
| 5 | Lock channel | On: the channel is fixed, UP/DOWN and number keys do not change it (default). Off: they do |
| 6 | Mode switching | Allowed (default) / not allowed: **\*** no longer switches the mode and the home screen hides the mode line |
| 7 | RX power save | Experimental, default off: receiver naps while the display is dark, in all modes (an open squelch keeps it awake) |
| 8 | TX PIN | Transmit PIN (default `0000`) |

### EEPROM Layout

```
Address     Size    Purpose
0x0000      0x1D00  CHIRP channel memories and radio configuration (0x1BD0-0x1BFF: persistent alarm list)
0x1D00      16B     Pager radio settings
0x1D10      0xF0    Pager settings, layout v2 (mode, PIN, 16 sequences, display flags); v1 is migrated automatically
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
- Size limit: 60 KB (linker script); currently ~38 KB

---

## Testing Checklist

Before deploying to hardware:

- [ ] Code compiles with zero warnings (`python3 build.py`)
- [ ] Firmware size is reasonable (under 60 KB)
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

## Support the project

If the firmware is useful to you, you can support its development: 

<a href="https://buymeacoffee.com/lukas.wieser"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee: support this project" height="48"></a>

# Feuerwehr ZVEI Pager Firmware - Developer README

**Status:** ✅ **Core firmware compiles and links successfully**

This is a Feuerwehr (German fire department) alarm pager firmware for the Quansheng UV-K5 radio, based on the minimal UV-K5 firmware. The system detects ZVEI 5-tone sequences and triggers an alarm with configurable parameters.

## Quick Start

### Build Firmware

```bash
cd C:\Users\test\source\repos\uv-k5-minimal
python3 build.py
```

Output:
- `build/k5-minimal.bin` - Firmware binary (15 KB) for flashing to UV-K5
- `build/k5-minimal.elf` - Debug symbols for analysis
- `build/k5-minimal.map` - Linker map file

### Flash to Hardware

(Requires UV-K5 programming cable and appropriate flasher tool)

```bash
# Example using uvflash or similar tool
uvflash write build/k5-minimal.bin
```

---

## Project Structure

```
uv-k5-minimal/
├── src/                    # Main firmware source
│   ├── app.c               # Central application state machine
│   ├── main.c              # Entry point, initialization
│   ├── alarm.c/.h          # Alarm FSM (30s timeout, 5-min RX window)
│   ├── zvei.c/.h           # ZVEI 5-tone detector (STUB - needs implementation)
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
├── FEUERWEHR_PAGER_STATUS.md   # Build status & feature checklist
├── IMPLEMENTATION_GUIDE.md     # Algorithm details for ZVEI & audio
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

### Standard Mode (Default, Silent)
1. Radio waits for ZVEI 5-tone sequence
2. Upon recognized tone:
   - Alarm sounds for 30 seconds (can be acknowledged with PTT)
   - After silence: 5-minute RX window opens (audio enabled)
3. Returns to silent monitoring

### Listening Mode
- Normal radio operation (audio always enabled)
- ZVEI detection still active in background

### Admin Mode (via Long-press MENU)
- PIN-protected configuration menu
- Default PIN: `1234`
- Configure ZVEI codes, alarm types, change PIN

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
- Configurable ZVEI codes (up to 2 supported, extensible to more)
- Persistent EEPROM storage
- Magic number validation for settings

✅ **Timing Precision**
- 10ms system tick as basic timing unit
- 30-second alarm duration
- 5-minute post-alarm RX window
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

### ⚠️ Needs Implementation
- **ZVEI Tone Detection Algorithm**
  - Current: Stub function (no actual tone detection)
  - Needed: IIR filter-based frequency detection
  - Complexity: Medium (see IMPLEMENTATION_GUIDE.md)

- **Audio Synthesis**
  - Current: Stubs using BK4819_SetAF(BK4819_AF_BEEP)
  - Needed: Confirm BK4819 tone generation works
  - Complexity: Low (once BK4819 API confirmed)

- **Menu UI Polish**
  - PIN entry needs visual feedback (dots, not raw numbers)
  - Better state display on LCD
  - Complexity: Low

- **Hardware Testing**
  - Flash firmware on actual UV-K5
  - Test ZVEI detection with real 5-tone sequences
  - Verify alarm triggering, acknowledgement
  - Complexity: Medium (requires hardware)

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
arm-none-eabi-gdb build/k5-minimal.elf
```

**Memory Profiling:**
Check `build/k5-minimal.map` for symbol sizes and memory layout.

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

**Supported Frequencies (Hz):**
- 1124, 1197, 1275, 1358, 1440, 1550, 1981

**Tone Timing:**
- Duration per tone: 80-150 ms (typical ~100 ms)
- Pause between tones: ~20 ms
- Complete sequence: ~600 ms (5 × 100 ms + 4 × 20 ms)

**Tolerance:**
- Frequency: ±2% (default, configurable)
- Duration: ±10 ms

---

## Configuration

### Admin Menu (Long-press MENU Button)

1. **Enter PIN** (default: 1234)
   - Use arrow keys to navigate
   - Press OK to select digit

2. **Main Menu**
   - **Mode Selection:** Standard / Listening
   - **Configure ZVEI Code 1:** Set 5 tone frequencies
   - **Configure ZVEI Code 2:** Set 5 tone frequencies
   - **Alarm Type (Code 1):** Tone1 / Tone2 / Siren
   - **Alarm Type (Code 2):** Tone1 / Tone2 / Siren
   - **Change PIN:** Set new 4-digit admin PIN
   - **Exit:** Return to main application

### EEPROM Layout

```
Address     Size    Purpose
0x0000      16B     Basic Settings (original firmware)
0x0010      256B    Pager Settings (codes, alarm types, PIN)
0x0110      3840B   Reserved for future use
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
- [ ] PTT acknowledges alarm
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
- Use `arm-none-eabi-nm -S build/k5-minimal.o | sort -k2 -rn` to find large symbols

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

1. Check FEUERWEHR_PAGER_STATUS.md for known issues
2. See IMPLEMENTATION_GUIDE.md for algorithm details
3. Review existing code comments for context
4. Test on actual hardware with known ZVEI sequences

---

**Last Updated:** 2026-12-12  
**Firmware Version:** 1.0.0 (alpha)  
**Binary Size:** 15,136 bytes  
**Status:** ✅ **Compiles & Links Successfully - Ready for Hardware Testing**

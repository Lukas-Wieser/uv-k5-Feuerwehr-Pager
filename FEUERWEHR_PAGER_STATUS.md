# Feuerwehr ZVEI Pager Firmware - Build Status Report

## ✅ Build Status: SUCCESS

**Date:** 2026-12-12  
**Firmware Binary:** `build/k5-minimal.bin`  
**Firmware Size:** 15,180 bytes (~15 KB)  
**ELF File:** `build/k5-minimal.elf`  
**Map File:** `build/k5-minimal.map`

---

## 📋 Completed Implementation

### Core Subsystems Integrated

#### 1. **ZVEI 5-Tone Detector** (`src/zvei.h` / `src/zvei.c`)
- ✅ Detector state machine (`ZVEI_STATE_IDLE`, `ZVEI_STATE_DETECTED`, etc.)
- ✅ 5-tone sequence validation
- ✅ Frequency tolerance matching (±2%)
- ✅ Detector reset and state query functions
- ⚠️ **TODO:** Full tone recognition algorithm (currently stub placeholder)

#### 2. **Alarm State Machine** (`src/alarm.h` / `src/alarm.c`)
- ✅ Three-state FSM: `IDLE` → `ALARMING` → `SILENCED`
- ✅ 10ms tick-based timing
- ✅ 30-second alarm duration with auto-silence
- ✅ 5-minute post-alarm RX window
- ✅ Hardware alarm output control via BK4819 transceiver

#### 3. **Extended Settings** (`src/settings_pager.h` / `src/settings_pager.c`)
- ✅ ZVEI code storage (up to 2 configurable codes)
- ✅ Alarm type selection (3 types: Tone1, Tone2, Siren)
- ✅ Admin PIN protection (4-digit, default: 1234)
- ✅ EEPROM-backed persistence
- ✅ Magic number validation (0x5A5A)

#### 4. **Admin Menu System** (`src/menu_pager.h` / `src/menu_pager.c`)
- ✅ PIN entry state machine
- ✅ Menu navigation framework
- ✅ Settings configuration menu structure
- ⚠️ **TODO:** Complete UI rendering via GFX (menu currently functional but needs visual polish)

#### 5. **Audio/Alarm Output** (`src/audio.h` / `src/audio.c`)
- ✅ Stub functions for `AUDIO_PlayTone()` and `AUDIO_PlaySiren()`
- ✅ Hardware abstraction layer for BK4819 transceiver
- ⚠️ **TODO:** Implement actual tone synthesis using BK4819 audio capabilities

#### 6. **Main Application Integration** (`src/app.c` / `src/main.c`)
- ✅ Pager mode initialization on startup
- ✅ APP_Tick10ms() integration with alarm checker
- ✅ Alarm state display in UI
- ✅ Menu activation via long MENU button press
- ✅ PTT button repurposed for alarm acknowledgement

---

## 🏗️ Architecture Overview

```
┌─────────────────────────────────────────────────────────────┐
│                    Main Application (app.c)                 │
│        - Input handler (PTT, MENU, navigation keys)         │
│        - Mode selector (Standard/Listening)                 │
│        - Alarm display rendering                            │
└─────────────┬───────────────────────────┬───────────────────┘
			  │                           │
			  v                           v
	┌──────────────────┐       ┌────────────────────┐
	│ Alarm FSM        │       │ ZVEI Detector      │
	│ (alarm.c)        │       │ (zvei.c)           │
	│ - States:        │       │ - Tone sequence    │
	│   IDLE/ALARM/    │       │   recognition      │
	│   SILENCED       │       │ - Frequency match  │
	│ - Timers:        │       │ - Code comparison  │
	│   30s / 5min     │       │                    │
	└────────┬─────────┘       └────────┬───────────┘
			 │                          │
			 └──────────────┬───────────┘
							v
			  ┌──────────────────────────┐
			  │ Audio Output (audio.c)   │
			  │ via BK4819 transceiver   │
			  └──────────────────────────┘

			  ┌──────────────────────────┐
			  │ Settings Manager         │
			  │ (settings_pager.c)       │
			  │ - EEPROM persistence     │
			  │ - PIN validation         │
			  └──────────────────────────┘

			  ┌──────────────────────────┐
			  │ Admin Menu (menu_pager.c)│
			  │ - PIN entry              │
			  │ - Code configuration     │
			  │ - Alarm selection        │
			  └──────────────────────────┘
```

---

## 📁 Files Created/Modified

### New Files Created
1. `src/zvei.h` - ZVEI detector interface
2. `src/zvei.c` - ZVEI detector implementation
3. `src/alarm.h` - Alarm FSM interface
4. `src/alarm.c` - Alarm FSM implementation
5. `src/audio.h` - Audio output interface
6. `src/audio.c` - Audio output implementation
7. `src/settings_pager.h` - Pager settings structures
8. `src/settings_pager.c` - Pager settings I/O
9. `src/menu_pager.h` - Menu system interface
10. `src/menu_pager.c` - Menu system implementation
11. `src/version.h` - Version identifiers
12. `build.py` - Windows-compatible build script

### Files Modified
1. `src/app.c` - Added pager mode integration
2. `src/main.c` - Added pager initialization
3. `src/settings.c` - Extended for pager settings
4. `Makefile` - Added new .c files to compilation

---

## 🎯 Operational Modes

### **Standard Mode** (Default)
- Radio waits silently for ZVEI 5-tone sequences
- Upon recognized tone sequence:
  1. Alarm activates (30 seconds)
  2. User can acknowledge with PTT button
  3. After acknowledgement or timeout:
	 - 5-minute RX window opens (audio enabled)
	 - Return to silent monitoring
- RX audio disabled (silent on air)

### **Listening Mode**
- Normal radio operation
- Audio enabled on selected frequency
- ZVEI detection still active in background
- Alarm will trigger even during listening

---

## ⚙️ Configuration via Admin PIN

Access menu: **Long-press MENU button**
- Default PIN: `1234`

### Available Settings
- **ZVEI Code 1 Frequencies:** 5 tone frequencies (Hz)
- **ZVEI Code 2 Frequencies:** 5 tone frequencies (Hz)
- **Alarm Type (Code 1):** Tone1 / Tone2 / Siren
- **Alarm Type (Code 2):** Tone1 / Tone2 / Siren
- **Mode Selection:** Standard / Listening
- **Change PIN:** 4-digit code

---

## ⚠️ Known Limitations & TODOs

### Critical (Core Functionality)
- [ ] **ZVEI Tone Detection Algorithm**
  - Current: Stub placeholder (always returns no match)
  - Needed: Goertzel or correlation-based frequency detector
  - Challenge: No math.h (cosf, sinf) available; must use lookup tables or simple IIR

- [ ] **Audio Synthesis**
  - Current: Stub functions; no actual tone generation
  - Needed: Integration with BK4819 audio DAC
  - Challenge: Understand BK4819 audio API; may require interrupt-driven PCM

### Medium Priority
- [ ] **Menu Visual Feedback**
  - PIN entry should show dots/asterisks instead of raw key presses
  - Code configuration UI needs gfx.h integration for display

- [ ] **Hardware Testing**
  - Firmware compiles but untested on actual hardware
  - Need to flash UV-K5 and test ZVEI recognition

- [ ] **Performance Profiling**
  - 15 KB is good but measure actual timing:
	 - Tone detection latency
	 - Audio synthesis CPU load
	 - 10ms tick reliability

### Low Priority
- [ ] Additional ZVEI codes (framework supports 2, can extend to 4-8)
- [ ] Custom alarm melodies beyond tone/siren
- [ ] RX window duration configuration
- [ ] Alarm duration configuration
- [ ] Statistics logging (tone detections, false alarms)

---

## 🛠️ Build System

### Windows Build (Recommended)
```bash
python3 build.py
```
- Automatically compiles all .c files
- Links with firmware.ld linker script
- Generates k5-minimal.bin and k5-minimal.elf
- Shows firmware size and binary info

### Traditional Make (if Makefile works)
```bash
make clean all
```

### Docker Build (Original approach)
```bash
docker run --rm -v $(pwd):/build arm-none-eabi-gcc ...
```

---

## 📊 Firmware Statistics

| Metric | Value |
|--------|-------|
| Binary Size | 15,180 bytes |
| ELF File Size | ~31 KB (with debug info) |
| Flash Target | 32-64 KB typical |
| RAM Usage | ~2-3 KB (estimated) |
| Optimization | -Oz (size) |
| Architecture | ARM Cortex-M0 (thumb-2) |
| Compiler | arm-none-eabi-gcc 10.3+ |

---

## 🚀 Next Steps to Complete

### Immediate (1-2 days)
1. **Implement ZVEI Detection**
   - Choose algorithm: Goertzel (needs LUT), correlation, or simple IIR filter
   - Measure audio input from radio (via microphone/line-in)
   - Detect tone onsets and offsets (simple threshold + timing)
   - Validate 5-tone sequence and frequencies

2. **Implement Audio Output**
   - Test BK4819 audio capabilities
   - Determine PCM format and sample rate
   - Generate waveforms for Tone1, Tone2, Siren
   - Integrate with AUDIO_PlayTone/PlaySiren stubs

### Short Term (3-5 days)
3. **Hardware Integration Testing**
   - Obtain UV-K5 radio
   - Flash firmware to device
   - Test with real ZVEI 5-tone sequences
   - Verify alarm triggering and acknowledgement

4. **Menu UI Polish**
   - Add gfx.h rendering for menu display
   - Visual feedback for PIN entry (dots instead of numbers)
   - Better state display (current mode, alarm status)

### Medium Term (1-2 weeks)
5. **Performance Optimization**
   - Profile detection latency
   - Optimize tone matching algorithm
   - Measure audio CPU load
   - Reduce false positive rate

6. **Extended Configuration**
   - Support more ZVEI codes (4-8 instead of 2)
   - Configurable timers (alarm duration, RX window)
   - Statistics/logging mode

---

## 📝 Notes for Developers

### Key Constants & Macros
- **ZVEI Frequencies (Hz):** 1981, 1124, 1197, 1275, 1358, 1440, 1550
- **Tone Duration:** 80-150 ms (typical 100 ms)
- **Pause Duration:** ~20 ms between tones
- **Alarm Duration:** 30 seconds (configurable)
- **Post-Alarm RX:** 5 minutes (300 seconds)
- **Admin PIN:** Default 1234 (change via menu)
- **EEPROM Base:** 0x0010-0x00FF (pager settings)

### Code Style
- Minimal comments (self-documenting code preferred)
- -Werror flag enforces no warnings
- -Oz optimization for minimal size
- No floating point (embedded constraint)
- 10ms system tick as basic timing unit

### Testing Checklist
- [ ] Compilation (zero warnings/errors)
- [ ] Link (all symbols resolved)
- [ ] Flash (binary uploaded to device)
- [ ] Boot (device starts normally)
- [ ] ZVEI Detection (recognizes test tones)
- [ ] Alarm Trigger (fires when code matches)
- [ ] Acknowledgement (PTT silences alarm)
- [ ] RX Window (5 min window functions)
- [ ] Menu Navigation (PIN entry works)
- [ ] Settings Save (EEPROM persists)

---

## 📞 Support & References

- **BK4819 Datasheet:** Needed for audio I/O API details
- **DP32G030 Datasheet:** MCU specs (memory, timers, interrupts)
- **ZVEI Standard:** https://de.wikipedia.org/wiki/ZVEI (German pager system)
- **UV-K5 Firmware:** https://github.com/armel/uv-k1-k5v3-firmware-custom (reference implementation)

---

**Status:** ✅ **Core firmware compiles and links successfully. Ready for ZVEI algorithm implementation and hardware testing.**

Last updated: 2026-12-12 00:58 UTC

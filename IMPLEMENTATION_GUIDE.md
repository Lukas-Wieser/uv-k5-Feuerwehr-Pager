# ZVEI Pager Firmware - Implementation Guide

## 1. ZVEI Tone Detection Algorithm

### Current State
- Stub implementation in `src/zvei.c`
- Functions defined but not functional
- No audio processing

### Challenge: No math.h (Embedded Constraint)
The firmware explicitly avoids libm to keep size minimal. Standard approaches need:
- `cosf()`, `sinf()` (Goertzel algorithm)
- `sqrtf()` (magnitude calculation)
- `atan2f()` (phase calculation)

### Recommended Solution: Simple IIR Filter + Threshold Detector

This approach avoids floating-point math and works within embedded constraints.

#### Algorithm Steps

1. **Input Audio Path**
   - Audio samples from radio RX (8 kHz or 16 kHz typical)
   - Feed into detector via `ZVEI_ProcessAudioSamples(int16_t *data, uint16_t count, uint16_t sample_rate)`
   - Accumulate samples in a circular buffer (200 ms window for 2048 samples @ 8 kHz)

2. **Tone Detection (Per Frequency)**

   For each of 7 ZVEI frequencies (1124, 1197, 1275, 1358, 1440, 1550, 1981 Hz):

   a) **Simple IIR Band-Pass Filter**
   ```c
   // 2nd-order Butterworth IIR for each frequency
   // Coefficients pre-calculated for target frequency
   y[n] = a0*x[n] + a1*x[n-1] + a2*x[n-2] - b1*y[n-1] - b2*y[n-2]

   // Store y[] values in circular buffer
   ```

   b) **Energy Detection (Magnitude)**
   ```c
   // Don't use sqrtf()! Use squared magnitude:
   energy[f] = sum(y[n]^2) / window_size

   // Or simpler: RMS approximation
   energy[f] = sum(abs(y[n])) / window_size
   ```

   c) **Threshold Check**
   ```c
   if (energy[f] > THRESHOLD) {
	   // Tone detected at frequency f
	   // Check timing: 80-150 ms sustained energy
   }
   ```

3. **Tone Timing Validation**
   - Track when each frequency crosses threshold
   - Measure sustain time (should be 80-150 ms)
   - Detect when it drops below threshold (pause ~20 ms expected)
   - Use 10ms system tick as reference timer

4. **Sequence Matching**
   - After 5 tones detected with correct timing:
	 - Store detected frequencies in `sDetector.detected_code[]`
	 - Set `sDetector.detected_tones = 5`
	 - Set state to `ZVEI_STATE_DETECTED`
   - Application checks via `ZVEI_MatchesCode()` to find matching configured code

### Implementation Outline

```c
// In src/zvei.c

#define ZVEI_FREQ_COUNT 7
#define ZVEI_TONE_DURATION_MIN_MS 80
#define ZVEI_TONE_DURATION_MAX_MS 150
#define ZVEI_PAUSE_DURATION_MS 20
#define ZVEI_BUFFER_SIZE 2048  // 256 ms @ 8 kHz

static uint16_t sZVEIFrequencies[ZVEI_FREQ_COUNT] = {
	1124, 1197, 1275, 1358, 1440, 1550, 1981
};

// IIR filter state per frequency
typedef struct {
	int16_t y_prev[2];     // Previous output samples
	int16_t x_prev[2];     // Previous input samples
	uint32_t energy_sum;   // Accumulated energy
	uint16_t sample_count; // Sample count in current window
	bool is_active;        // Current tone state
	uint32_t active_time_ms; // Duration tone has been active
} FrequencyDetector_t;

static FrequencyDetector_t sFreqDetectors[ZVEI_FREQ_COUNT];
static ZVEI_Code_t sCurrentTone;  // Currently detected tone
static uint8_t sToneCount;        // Number of tones in sequence
static uint32_t sLastToneTime;    // Time of last tone

// Pre-calculated IIR coefficients for each frequency @ 8 kHz
// Generate using Python scipy.signal.butter or similar
static const int16_t sIIRCoeffs[ZVEI_FREQ_COUNT][5] = {
	// Format: a0, a1, a2, -b1 (negated), -b2 (negated)
	// These are scaled by 32768 to avoid floating point
	// Example for 1124 Hz (placeholder values):
	{ 1024, 2048, 1024, 16384, -8192 }, // Adjust with real coefficients
	// ... more for other frequencies
};

void ZVEI_ProcessAudioSamples(const int16_t *data, uint16_t count, uint16_t sample_rate)
{
	if (!data || count == 0) return;

	for (int i = 0; i < count; i++) {
		int16_t sample = data[i];

		// Process through each frequency detector
		for (int f = 0; f < ZVEI_FREQ_COUNT; f++) {
			FrequencyDetector_t *det = &sFreqDetectors[f];

			// Apply IIR filter
			int32_t y = (int32_t)sIIRCoeffs[f][0] * sample
					  + (int32_t)sIIRCoeffs[f][1] * det->x_prev[0]
					  + (int32_t)sIIRCoeffs[f][2] * det->x_prev[1]
					  + (int32_t)sIIRCoeffs[f][3] * det->y_prev[0]
					  + (int32_t)sIIRCoeffs[f][4] * det->y_prev[1];
			y >>= 15;  // Scale back

			det->x_prev[1] = det->x_prev[0];
			det->x_prev[0] = sample;
			det->y_prev[1] = det->y_prev[0];
			det->y_prev[0] = y;

			// Accumulate energy
			det->energy_sum += (y * y) >> 16;  // Avoid overflow
			det->sample_count++;

			// Every 80 samples (10 ms @ 8 kHz), check energy level
			if (det->sample_count >= 80) {
				uint32_t energy = det->energy_sum / det->sample_count;
				det->energy_sum = 0;
				det->sample_count = 0;

				// Check threshold
				bool is_now_active = (energy > ZVEI_ENERGY_THRESHOLD);

				if (is_now_active && !det->is_active) {
					// Tone just started
					det->active_time_ms = 0;
					det->is_active = true;
				} else if (is_now_active) {
					// Tone continuing
					det->active_time_ms += 10;
				} else if (!is_now_active && det->is_active) {
					// Tone just ended
					if (det->active_time_ms >= ZVEI_TONE_DURATION_MIN_MS &&
						det->active_time_ms <= ZVEI_TONE_DURATION_MAX_MS) {
						// Valid tone detected
						ZVEI_OnToneDetected(sZVEIFrequencies[f], det->active_time_ms);
					}
					det->is_active = false;
				}
			}
		}
	}
}

// Called when a valid tone is detected
static void ZVEI_OnToneDetected(uint16_t frequency, uint32_t duration_ms)
{
	// Check if we're waiting for the next tone
	uint32_t time_since_last = /* get_time_ms() */ - sLastToneTime;

	if (sToneCount == 0) {
		// First tone of sequence
		sCurrentTone.tone1 = frequency;
		sToneCount = 1;
		sLastToneTime = /* get_time_ms() */;
	} else if (time_since_last < (ZVEI_PAUSE_DURATION_MS + 100) && sToneCount < 5) {
		// Within pause window, next tone in sequence
		uint16_t *tone_ptr = (&sCurrentTone.tone1) + (sToneCount - 1);
		*tone_ptr = frequency;
		sToneCount++;
		sLastToneTime = /* get_time_ms() */;

		if (sToneCount == 5) {
			// Complete sequence detected!
			sDetector.detected_code[0] = sCurrentTone.tone1;
			sDetector.detected_code[1] = sCurrentTone.tone2;
			sDetector.detected_code[2] = sCurrentTone.tone3;
			sDetector.detected_code[3] = sCurrentTone.tone4;
			sDetector.detected_code[4] = sCurrentTone.tone5;
			sDetector.detected_tones = 5;
			sDetector.state = ZVEI_STATE_DETECTED;
		}
	} else {
		// Pause too long or too short - reset sequence
		sToneCount = 0;
		sCurrentTone.tone1 = frequency;
		sToneCount = 1;
		sLastToneTime = /* get_time_ms() */;
	}
}
```

### Obtaining IIR Coefficients

Use Python + scipy:

```python
from scipy.signal import butter
import numpy as np

# Design 2nd-order Butterworth band-pass filter
# Center frequency: f_target Hz
# Sample rate: 8000 Hz
# Q: 2.0 (narrow band)

f_target = 1124  # Hz
fs = 8000        # Hz
Q = 2.0
f_normalized = f_target / fs

b, a = butter(2, [f_normalized * 0.9, f_normalized * 1.1], btype='band')
print(f"b = {b}")  # a0, a1, a2
print(f"a = {a}")  # 1, b1, b2 (a[0] = 1 always)

# Scale for integer math (multiply by 2^15 = 32768)
a0, a1, a2 = b[0] * 32768, b[1] * 32768, b[2] * 32768
b1, b2 = -a[1] * 32768, -a[2] * 32768
print(f"Scaled: {int(a0)}, {int(a1)}, {int(a2)}, {int(b1)}, {int(b2)}")
```

---

## 2. Audio Output Implementation

### Current State
- Stub functions in `src/audio.c`
- BK4819 transceiver available but not configured for audio synthesis

### Understanding BK4819 Audio Capabilities

The BK4819 is a full-featured radio transceiver IC. Check the datasheet for:
- **Audio DAC:** Can it output PCM samples directly?
- **Built-in Tone Gen:** Does it have DTMF or tone generation?
- **Speaker Control:** How is audio routed to speaker (GPIO, PWM, I2S)?

### Implementation Option A: Built-in Tone Generation (Simplest)

If BK4819 supports DTMF-like tone generation:

```c
// In src/audio.c

void AUDIO_PlayTone(uint16_t frequency_hz, uint16_t duration_ms)
{
	// Check if BK4819 supports tone generation
	// If so, configure it for single frequency
	// Start generation
	// Set timer for duration_ms
	// Stop generation when timer expires

	// Pseudo-code (adjust based on BK4819 API):
	BK4819_SetToneFrequency(frequency_hz);
	BK4819_StartTone();
	systick_wait(duration_ms);
	BK4819_StopTone();
}

void AUDIO_PlaySiren(uint16_t duration_ms)
{
	// Alternate between two frequencies
	uint16_t f1 = 800, f2 = 1200;
	uint32_t start_time = get_time_ms();
	bool is_low = true;

	while ((get_time_ms() - start_time) < duration_ms) {
		BK4819_SetToneFrequency(is_low ? f1 : f2);
		BK4819_StartTone();
		systick_wait(100);  // 100 ms per tone
		BK4819_StopTone();
		is_low = !is_low;
	}
}
```

### Implementation Option B: PCM Playback via DAC (More Complex)

If BK4819 requires PCM samples:

```c
// In src/audio.c

#define PCM_SAMPLE_RATE 8000
#define PCM_BUFFER_SIZE 1024

static int16_t sPCMBuffer[PCM_BUFFER_SIZE];
static uint16_t sPlaybackPos = 0;
static bool sIsPlaying = false;

// Generate sine-wave samples (pre-calculated, no floating point)
static const int16_t sSineTable[256] = {
	0, 101, 201, 301, 401, 501, 601, 700,
	799, 897, 995, 1092, 1189, 1285, 1380, 1474,
	// ... (256 values, 0 to 2*pi)
};

static void GenerateTone(uint16_t frequency_hz, int16_t *buffer, uint16_t samples)
{
	// Calculate phase increment per sample
	// phase_inc = (frequency_hz / sample_rate) * 256
	uint16_t phase_inc = (frequency_hz << 8) / PCM_SAMPLE_RATE;
	uint16_t phase = 0;

	for (uint16_t i = 0; i < samples; i++) {
		uint8_t table_idx = phase >> 8;  // Integer part as table index
		buffer[i] = (sSineTable[table_idx] * 20000) >> 15;  // Scale for audio
		phase += phase_inc;
	}
}

void AUDIO_PlayTone(uint16_t frequency_hz, uint16_t duration_ms)
{
	uint16_t total_samples = (duration_ms * PCM_SAMPLE_RATE) / 1000;

	// Generate samples in chunks
	for (uint16_t i = 0; i < total_samples; i += PCM_BUFFER_SIZE) {
		uint16_t chunk_size = (total_samples - i > PCM_BUFFER_SIZE) ?
							  PCM_BUFFER_SIZE : (total_samples - i);
		GenerateTone(frequency_hz, sPCMBuffer, chunk_size);

		// Send to BK4819 DAC
		BK4819_SendPCMSamples(sPCMBuffer, chunk_size);
	}
}

void AUDIO_PlaySiren(uint16_t duration_ms)
{
	uint16_t total_samples = (duration_ms * PCM_SAMPLE_RATE) / 1000;
	uint16_t f1 = 800, f2 = 1200;
	bool use_f1 = true;

	for (uint16_t i = 0; i < total_samples; i += PCM_BUFFER_SIZE) {
		uint16_t chunk_size = (total_samples - i > PCM_BUFFER_SIZE) ?
							  PCM_BUFFER_SIZE : (total_samples - i);

		// Alternate frequency every 100ms (800 samples)
		if ((i % 800) < 400) {
			GenerateTone(f1, sPCMBuffer, chunk_size);
		} else {
			GenerateTone(f2, sPCMBuffer, chunk_size);
		}

		BK4819_SendPCMSamples(sPCMBuffer, chunk_size);
	}
}
```

### Investigation Steps

1. **Examine existing code:**
   - Look at `src/bk4819.h` for audio-related functions
   - Check if `BK4819_SetModulation()`, `BK4819_StartTone()`, etc. exist
   - Review any existing audio output paths in `src/app.c`

2. **Check hardware register maps:**
   - BK4819 datasheet → audio control registers
   - Determine if tone gen is built-in or requires PWM/DAC

3. **Test approach:**
   - Start with simplest: try built-in tone gen (Option A)
   - If that works, integrate immediately
   - If not, implement Option B (PCM + interrupt-driven DAC)

---

## 3. Integration Checklist

### Phase 1: Get ZVEI Detection Working
- [ ] Implement ZVEI_ProcessAudioSamples() with IIR filters
- [ ] Hook audio input into detector
- [ ] Test with known 5-tone sequences
- [ ] Verify false-positive rate is low
- [ ] Tune threshold to actual hardware levels

### Phase 2: Get Audio Output Working
- [ ] Determine BK4819 audio API
- [ ] Implement AUDIO_PlayTone()
- [ ] Implement AUDIO_PlaySiren()
- [ ] Test tone playback quality
- [ ] Adjust frequency/duration if needed

### Phase 3: Integration Testing
- [ ] Load firmware on UV-K5
- [ ] Configure ZVEI codes via admin menu
- [ ] Test alarm trigger with real 5-tone
- [ ] Verify alarm audio plays correctly
- [ ] Test PTT acknowledgement
- [ ] Verify 5-min RX window works

### Phase 4: Deployment
- [ ] Fine-tune detection sensitivity
- [ ] Add logging for diagnostics
- [ ] Document configuration procedure
- [ ] Create user manual for fire department
- [ ] Deploy to actual pagers

---

## 4. Performance Optimization Tips

### ZVEI Detection
- Pre-calculate all IIR coefficients as compile-time constants
- Use integer math exclusively (no floating point)
- Minimize memory allocation (use static buffers)
- Process in streaming fashion (don't buffer entire audio)

### Audio Synthesis
- Pre-generate sine tables (can be small, interpolate if needed)
- Use lookup tables for all trig functions
- Avoid any malloc/free in hot paths
- Keep PCM buffers small to fit in RAM

### Overall
- Profile with actual audio data before optimizing prematurely
- Measure CPU load every 10ms (can't exceed 100%)
- Monitor for audio glitches (buffer underruns)
- Test with low battery voltage

---

## 5. Useful Resources

- **IIR Filter Design:** https://en.wikipedia.org/wiki/Butterworth_filter
- **Goertzel Algorithm (reference):** https://en.wikipedia.org/wiki/Goertzel_algorithm
- **Phase Accumulator Oscillator:** https://en.wikipedia.org/wiki/Numerically_controlled_oscillator
- **ARM Cortex-M0 Optimization:** ARM Cortex-M0 Technical Reference Manual

---

**Next step:** Examine `src/bk4819.h` to determine audio capabilities, then implement ZVEI detection.

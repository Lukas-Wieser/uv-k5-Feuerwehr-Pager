#!/usr/bin/env python3
"""Offline check of a ZVEI 5-tone WAV file (no radio needed).

Splits the audio into 10 ms frames, finds which of the 11 ZVEI frequencies
is dominant, and prints the tone sequence with timing, level and frequency
offset. Use it to verify that a test file is a valid ZVEI sequence before
blaming the radio, and to see what the BK4819 decoder has to cope with.

    python tools/zvei_wav_check.py test/5-Ton-Folge_12345.wav

Requires numpy.
"""

from __future__ import annotations

import sys
import wave

import numpy as np

# index 0..10 = digits 1..9, 0, R (same order as the firmware's tone index)
FREQS = [1060, 1160, 1270, 1400, 1530, 1670, 1830, 2000, 2200, 2400, 2600]
SYMBOLS = "1234567890R"
FRAME_MS = 10
MIN_TONE_MS = 40          # ignore shorter bursts
LEVEL_RATIO = 0.5         # dominant bin must hold this share of the frame energy


def read_mono(path: str) -> tuple[np.ndarray, int]:
    with wave.open(path) as w:
        rate, channels, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
        raw = w.readframes(w.getnframes())
    if width != 2:
        sys.exit("only 16-bit PCM WAV files are supported")
    data = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    return data.reshape(-1, channels).mean(axis=1), rate


def goertzel_power(frame: np.ndarray, freq: float, rate: int) -> float:
    n = np.arange(len(frame))
    window = np.hanning(len(frame))
    ref = np.exp(-2j * np.pi * freq * n / rate)
    return float(abs(np.sum(frame * window * ref)) ** 2)


def dominant_symbol(frame: np.ndarray, rate: int) -> tuple[int | None, float]:
    powers = np.array([goertzel_power(frame, f, rate) for f in FREQS])
    total = float(np.sum(frame ** 2) * np.sum(np.hanning(len(frame)) ** 2)) + 1e-12
    best = int(np.argmax(powers))
    if powers[best] / total < LEVEL_RATIO * 0.5:
        return None, 0.0
    return best, float(np.sqrt(np.mean(frame ** 2)))


def refine_frequency(segment: np.ndarray, rate: int, nominal: int) -> float:
    # parabolic-free brute force search +-3% around the nominal tone
    candidates = np.linspace(nominal * 0.97, nominal * 1.03, 61)
    powers = [goertzel_power(segment, f, rate) for f in candidates]
    return float(candidates[int(np.argmax(powers))])


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    audio, rate = read_mono(sys.argv[1])
    step = rate * FRAME_MS // 1000
    labels: list[int | None] = []
    levels: list[float] = []
    for start in range(0, len(audio) - step + 1, step):
        sym, level = dominant_symbol(audio[start:start + step], rate)
        labels.append(sym)
        levels.append(level)

    tones = []          # (symbol, start_frame, end_frame)
    i = 0
    while i < len(labels):
        if labels[i] is None:
            i += 1
            continue
        j = i
        while j < len(labels) and labels[j] == labels[i]:
            j += 1
        if (j - i) * FRAME_MS >= MIN_TONE_MS:
            tones.append((labels[i], i, j))
        i = j

    peak = max(levels) if levels else 0.0
    print(f"{sys.argv[1]}: {len(audio) / rate:.2f} s, {rate} Hz, peak rms {peak:.3f}")
    print(f"{'t[s]':>7} {'len[ms]':>8} {'sym':>4} {'nominal':>8} {'measured':>9} {'dev%':>6}")
    sequence = ""
    for sym, a, b in tones:
        seg = audio[a * step:b * step]
        measured = refine_frequency(seg, rate, FREQS[sym])
        dev = (measured / FREQS[sym] - 1) * 100
        print(f"{a * FRAME_MS / 1000:7.2f} {(b - a) * FRAME_MS:8d} {SYMBOLS[sym]:>4} "
              f"{FREQS[sym]:8d} {measured:9.1f} {dev:6.2f}")
        sequence += SYMBOLS[sym]
    print(f"\nsymbol sequence: {sequence}")

    # Gap between groups: five symbols form one code, a long pause separates repeats
    gaps = [(tones[k + 1][1] - tones[k][2]) * FRAME_MS for k in range(len(tones) - 1)]
    if gaps:
        print(f"gaps between tones [ms]: min {min(gaps)}, max {max(gaps)}")


if __name__ == "__main__":
    main()

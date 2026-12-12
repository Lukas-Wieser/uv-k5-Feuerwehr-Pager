#!/usr/bin/env python3
"""Generate a ZVEI 5-tone test WAV (mono, 16 bit) for playback via SDR/FM modulator.

Digit -> frequency: 0=2400, 1=1060, 2=1160, 3=1270, 4=1400, 5=1530, 6=1670,
7=1830, 8=2000, 9=2200, R=2600 Hz. A repeated digit must be written as R.

Example: python tools/zvei_wav_gen.py 30108 test/5-Ton-Folge_30108.wav
"""

import argparse
import math
import struct
import wave

FREQS = {"0": 2400, "1": 1060, "2": 1160, "3": 1270, "4": 1400,
         "5": 1530, "6": 1670, "7": 1830, "8": 2000, "9": 2200, "R": 2600}


def tone(freq: float, ms: int, rate: int, amplitude: float) -> list[int]:
    count = rate * ms // 1000
    fade = min(count // 10, rate // 1000)  # 1 ms ramps avoid clicks
    out = []
    for n in range(count):
        gain = 1.0
        if fade:
            gain = min(1.0, n / fade, (count - 1 - n) / fade)
        out.append(int(32767 * amplitude * gain * math.sin(2 * math.pi * freq * n / rate)))
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("code", help="five symbols, 0-9 or R")
    parser.add_argument("output")
    parser.add_argument("--rate", type=int, default=48000)
    parser.add_argument("--tone-ms", type=int, default=70)
    parser.add_argument("--pause-ms", type=int, default=600, help="pause between the two repeats")
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--amplitude", type=float, default=0.5, help="peak, 0..1")
    parser.add_argument("--lead-ms", type=int, default=250)
    parser.add_argument("--hf-gain", type=float, default=1.0,
                        help="extra gain for tones of 2400 Hz and above (0 and R)")
    args = parser.parse_args()

    code = args.code.upper()
    if len(code) != 5 or any(c not in FREQS for c in code):
        parser.error("code must be five symbols 0-9 or R")

    samples = [0] * (args.rate * args.lead_ms // 1000)
    for repeat in range(args.repeats):
        for symbol in code:
            gain = args.hf_gain if FREQS[symbol] >= 2400 else 1.0
            samples += tone(FREQS[symbol], args.tone_ms, args.rate,
                            min(1.0, args.amplitude * gain))
        if repeat < args.repeats - 1:
            samples += [0] * (args.rate * args.pause_ms // 1000)
    samples += [0] * (args.rate * args.lead_ms // 1000)

    with wave.open(args.output, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(args.rate)
        wav.writeframes(struct.pack("<%dh" % len(samples), *samples))
    print("wrote", args.output, "-", len(samples) / args.rate, "s")


if __name__ == "__main__":
    main()

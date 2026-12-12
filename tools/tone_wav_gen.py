#!/usr/bin/env python3
"""Play a continuous tone (e.g. 2400 Hz) as WAV for SDR/FM-modulator tests.

Example: python tools/tone_wav_gen.py 2400 test/tone_2400.wav --seconds 90
"""

import argparse
import math
import struct
import wave


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("freq", type=float, help="tone frequency in Hz")
    parser.add_argument("output")
    parser.add_argument("--seconds", type=float, default=60.0)
    parser.add_argument("--rate", type=int, default=48000)
    parser.add_argument("--amplitude", type=float, default=0.083,
                        help="peak 0..1 (default matches test/5-Ton-Folge_12345.wav)")
    args = parser.parse_args()

    count = int(args.rate * args.seconds)
    samples = [int(32767 * args.amplitude * math.sin(2 * math.pi * args.freq * n / args.rate))
               for n in range(count)]
    with wave.open(args.output, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(args.rate)
        wav.writeframes(struct.pack("<%dh" % len(samples), *samples))
    print("wrote", args.output)


if __name__ == "__main__":
    main()

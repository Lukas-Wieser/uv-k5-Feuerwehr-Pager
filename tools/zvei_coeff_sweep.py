#!/usr/bin/env python3
"""Sweep one BK4819 SelCall coefficient while a continuous tone is received.

Play a continuous tone (tools/tone_wav_gen.py) on the receive channel, then run:

    python tools/zvei_coeff_sweep.py COM8 --index 9

For each signed Q7 coefficient the script writes REG_09, waits and counts which
5-tone symbols the chip reports. Close any other console on the port first.
Nominal coefficients (fs ~ 8.4 kHz): 1060 Hz=90, 2000 Hz=11, 2200 Hz=-8,
2400 Hz=-27, 2600 Hz=-45.
"""

import argparse
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from k5tools.console import K5Console  # noqa: E402


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("port")
    parser.add_argument("--index", type=int, default=9, help="symbol index to sweep (0-14)")
    parser.add_argument("--start", type=int, default=-30)
    parser.add_argument("--stop", type=int, default=10)
    parser.add_argument("--dwell", type=float, default=0.8, help="seconds per coefficient")
    args = parser.parse_args()

    with K5Console(args.port) as k:
        k.set_events(True)
        # park the spare detectors at ~0 Hz so they cannot answer
        for spare in (11, 12, 13, 14):
            if spare != args.index:
                k.write_reg(0x09, (spare << 12) | 0x7F)

        print("coef  detected symbols (index:count)")
        for coef in range(args.start, args.stop + 1):
            k.write_reg(0x09, (args.index << 12) | (coef & 0xFF))
            # the chip only reports a change of symbol, so restart the detector
            k.write_reg(0x24, 0)
            k.write_reg(0x24, 0x8C2E)
            seen: Counter[str] = Counter()
            for _, line in k.events(args.dwell):
                parts = line.split()
                if len(parts) >= 3 and parts[0] == "I" and parts[2].startswith("C"):
                    seen[parts[2][1:]] += 1
            summary = " ".join("%s:%d" % item for item in sorted(seen.items())) or "-"
            print("%4d  %s" % (coef, summary))


if __name__ == "__main__":
    main()

# k5 command-line tools

One `k5` command for flashing, EEPROM backup and talking to k5-minimal's
debug console over the programming cable.

## Install

```sh
python3 -m venv .venv          # from the repo root
.venv/bin/pip install -e tools
.venv/bin/k5 --help
```

The serial port is auto-detected when exactly one USB serial adapter is
plugged in. Otherwise pass `--port /dev/cu.usbserial-XXXX` (before the
subcommand) or set `K5_PORT`. `k5 ports` shows what's connected.

## Commands

| Command | Radio must be running | What it does |
|---|---|---|
| `k5 ports` | – | list serial ports, `*` marks the likely cable |
| `k5 flash [IMAGE]` | bootloader (hold PTT at power-on) | flash a raw `.bin`, default `build/k5-minimal.bin` |
| `k5 backup FILE` | stock / F4HWN | read the 8 KiB EEPROM (read-only) |
| `k5 version` | k5-minimal | firmware version |
| `k5 reg read 58 59` / `k5 reg write 58 33C3` | k5-minimal | BK4819 registers (hex) |
| `k5 tune 144.390` | k5-minimal | tune (MHz) |
| `k5 console` | k5-minimal | interactive console (`k5 console --help` lists commands) |

Only one program can hold the serial port at a time.

The console's asynchronous event lines (`I ...`, `D ...`) are off after every power-up;
`e 1` switches them on (`K5Console.set_events(True)` from Python). While the RX power
save option is on, register reads are unreliable between listening windows.

## Library

The modules are usable from Python too: `k5tools.protocol.Link` (stock
framing), `k5tools.flash`, `k5tools.eeprom`, `k5tools.console.K5Console`.

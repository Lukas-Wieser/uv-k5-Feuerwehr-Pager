"""k5: command-line tools for the Quansheng UV-K5 pager firmware."""

from __future__ import annotations

import os
import sys
import threading
import time
from pathlib import Path

import click
from serial.tools import list_ports

from . import eeprom as eeprom_mod
from . import flash as flash_mod
from .console import K5Console
from .protocol import Link

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_IMAGE = REPO_ROOT / "build" / "uv-k5-pager.bin"


# ---------------------------------------------------------------- port handling

def _candidate_ports() -> list:
    """USB serial adapters (the programming cable), excluding modems/Bluetooth."""
    out = []
    for p in list_ports.comports():
        name = p.device
        if sys.platform == "darwin" and not name.startswith("/dev/cu."):
            continue
        if "usbserial" in name or "ttyUSB" in name or "wchusbserial" in name or (
                p.vid is not None and "usbmodem" not in name):
            out.append(p)
    return out


def resolve_port(port: str | None) -> str:
    if port:
        return port
    found = _candidate_ports()
    if len(found) == 1:
        return found[0].device
    if not found:
        raise click.UsageError("no USB serial adapter found; is the programming cable plugged in? "
                               "(see `k5 ports`, or pass --port)")
    names = ", ".join(p.device for p in found)
    raise click.UsageError(f"several serial adapters found ({names}); pass --port or set K5_PORT")


def _port(ctx: click.Context) -> str:
    return resolve_port(ctx.obj["port"])


def _parse_hex(value: str, limit: int, what: str) -> int:
    try:
        v = int(value, 16)
    except ValueError:
        raise click.BadParameter(f"{value!r} is not a hex number", param_hint=what)
    if not 0 <= v <= limit:
        raise click.BadParameter(f"must be 0..{limit:X}", param_hint=what)
    return v


def _mhz_to_10hz(text: str) -> int:
    """'144.39' -> 14439000. Exact decimal parsing, no float rounding."""
    whole, _, frac = text.strip().partition(".")
    if not whole.isdigit() or (frac and not frac.isdigit()) or len(frac) > 5:
        raise click.BadParameter(f"{text!r}: give MHz like 144.390 (at most 5 decimals)",
                                 param_hint="FREQ")
    return int(whole) * 100000 + int(frac.ljust(5, "0") or 0)


def _console(ctx: click.Context) -> K5Console:
    port = _port(ctx)
    try:
        return K5Console(port)
    except Exception as e:          # serial.SerialException and friends
        raise click.ClickException(f"can't open {port}: {e}")


# ---------------------------------------------------------------- root

@click.group(context_settings={"help_option_names": ["-h", "--help"]})
@click.option("-p", "--port", envvar="K5_PORT", metavar="DEVICE",
              help="Serial device of the programming cable. Default: $K5_PORT, or "
                   "auto-detect if exactly one USB serial adapter is present.")
@click.pass_context
def cli(ctx: click.Context, port: str | None) -> None:
    """Tools for the Quansheng UV-K5 pager firmware.

    \b
    Flashing and EEPROM backup talk to the radio's bootloader / stock firmware.
    console, version and reg need the pager firmware running.
    """
    ctx.obj = {"port": port}


@cli.command()
def ports() -> None:
    """List serial ports and show which looks like the programming cable."""
    likely = {p.device for p in _candidate_ports()}
    for p in sorted(list_ports.comports(), key=lambda p: p.device):
        if sys.platform == "darwin" and not p.device.startswith("/dev/cu."):
            continue
        mark = "*" if p.device in likely else " "
        desc = p.description if p.description and p.description != "n/a" else ""
        click.echo(f"{mark} {p.device}  {desc}")
    if not likely:
        click.echo("no USB serial adapter found", err=True)


# ---------------------------------------------------------------- bootloader / stock firmware

@cli.command()
@click.argument("image", required=False, type=click.Path(exists=True, dir_okay=False, path_type=Path))
@click.option("--retries", default=5, show_default=True, help="Attempts per 256-byte block.")
@click.option("--version-string", default="*.01.23", show_default=True,
              help="Version sent to the bootloader.")
@click.option("--wait", default=30, show_default=True, help="Seconds to wait for the bootloader.")
@click.pass_context
def flash(ctx: click.Context, image: Path | None, retries: int, version_string: str, wait: int) -> None:
    """Flash a raw firmware IMAGE (default: build/uv-k5-pager.bin).

    Put the radio in bootloader mode first: hold PTT while switching it on
    (the flashlight LED lights). Use the raw .bin, not .packed.bin.
    """
    image = image or DEFAULT_IMAGE
    if not image.exists():
        raise click.UsageError(f"{image} not found; build first or pass an IMAGE")
    data = image.read_bytes()
    try:
        flash_mod.check_image(data)
    except flash_mod.FlashError as e:
        raise click.ClickException(str(e))

    port = _port(ctx)
    click.echo(f"{image.name}: {len(data)} bytes, port {port}")
    with Link(port) as link:
        click.echo("waiting for bootloader... (hold PTT while switching the radio on)")
        try:
            click.echo(f"bootloader {flash_mod.wait_for_bootloader(link, wait)}")
            with click.progressbar(length=len(data), label="flashing", show_pos=True) as bar:
                done = [0]

                def progress(n: int, total: int, attempt: int) -> None:
                    if attempt > 1:
                        click.echo(f"\n  block at 0x{n - 1 & ~0xFF:04X} needed {attempt} attempts")
                    bar.update(n - done[0])
                    done[0] = n

                flash_mod.flash(link, data, version_string, retries, progress)
        except flash_mod.FlashError as e:
            raise click.ClickException(str(e))
    click.echo("done. Switch the radio off and on to start the new firmware.")


@cli.command()
@click.argument("output", type=click.Path(dir_okay=False, writable=True, path_type=Path))
@click.option("--size", default="0x2000", show_default=True, help="Bytes to read (hex or decimal).")
@click.option("--force", is_flag=True, help="Overwrite OUTPUT if it exists.")
@click.pass_context
def backup(ctx: click.Context, output: Path, size: str, force: bool) -> None:
    """Back up the EEPROM to OUTPUT (radio running stock/F4HWN firmware).

    Read-only. Doesn't work while the radio runs k5-minimal.
    """
    if output.exists() and not force:
        raise click.UsageError(f"{output} exists; pass --force to overwrite")
    nbytes = int(size, 0)
    port = _port(ctx)
    with Link(port) as link:
        try:
            with click.progressbar(length=nbytes, label="reading", show_pos=True) as bar:
                done = [0]

                def progress(n: int, total: int) -> None:
                    bar.update(n - done[0])
                    done[0] = n

                version, data = eeprom_mod.read(link, nbytes, progress)
        except TimeoutError as e:
            raise click.ClickException(f"{e}. Is the radio on and running stock/F4HWN firmware?")
    output.write_bytes(data)
    click.echo(f"radio firmware {version}; wrote {len(data)} bytes to {output}")


# ---------------------------------------------------------------- k5-minimal console

@cli.command()
@click.pass_context
def console(ctx: click.Context) -> None:
    """Interactive pager firmware debug console.

    \b
    Commands (hex unless noted):
      v                version
      r RR             read BK4819 register
      w RR VVVV        write BK4819 register
      t FREQ           tune, decimal 10 Hz units (14439000 = 144.390 MHz)
      d N              read N words from the FSK FIFO
      p N              words to auto-read per FIFO-almost-full interrupt
      Events: "I ssss Cx A/X Bbbbb Rrrr" 5-tone symbol index, RSSI-gate result,
              raw REG_0B and RSSI (REG_67 & 0x1FF; dBm = value / 2 - 160);
              "I ssss" other interrupt status; "D ..." FIFO words.
    Ctrl-D or Ctrl-C to quit.
    """
    k = _console(ctx)
    click.echo(f"connected to {k.ser.port}; type commands, Ctrl-D to quit", err=True)

    def printer() -> None:
        while True:
            ts, line = k.lines.get()
            timestamp = time.strftime("%H:%M:%S", time.localtime(ts))
            milliseconds = int((ts % 1) * 1000)
            click.echo(f"{timestamp}.{milliseconds:03d} {line}")

    threading.Thread(target=printer, daemon=True).start()
    try:
        for line in sys.stdin:
            if line.strip():
                k.send(line.strip())
    except KeyboardInterrupt:
        pass
    finally:
        time.sleep(0.2)           # let the last replies print
        k.close()


@cli.command()
@click.pass_context
def version(ctx: click.Context) -> None:
    """Show the k5-minimal firmware version."""
    with _console(ctx) as k:
        click.echo(k.version())


@cli.group()
def reg() -> None:
    """Read or write BK4819 registers (k5-minimal)."""


@reg.command("read")
@click.argument("registers", nargs=-1, required=True)
@click.pass_context
def reg_read(ctx: click.Context, registers: tuple[str, ...]) -> None:
    """Read one or more REGISTERS (hex), e.g. `k5 reg read 58 59 5c`."""
    regs = [_parse_hex(r, 0x7F, "REGISTER") for r in registers]
    with _console(ctx) as k:
        for r in regs:
            click.echo(f"{r:02X} = {k.read_reg(r):04X}")


@reg.command("write")
@click.argument("register")
@click.argument("value")
@click.pass_context
def reg_write(ctx: click.Context, register: str, value: str) -> None:
    """Write VALUE (hex) to REGISTER (hex), then read it back."""
    r = _parse_hex(register, 0x7F, "REGISTER")
    v = _parse_hex(value, 0xFFFF, "VALUE")
    with _console(ctx) as k:
        k.write_reg(r, v)
        click.echo(f"{r:02X} = {k.read_reg(r):04X}")


@cli.command()
@click.argument("freq")
@click.pass_context
def tune(ctx: click.Context, freq: str) -> None:
    """Tune to FREQ in MHz (k5-minimal).

    Example: `k5 tune 144.390`
    """
    f = _mhz_to_10hz(freq)
    with _console(ctx) as k:
        try:
            k.tune(f)
        except RuntimeError as e:
            raise click.ClickException(str(e))
    click.echo(f"tuned to {f // 100000}.{f % 100000:05d} MHz")


def main() -> None:
    cli(prog_name=os.path.basename(sys.argv[0]) or "k5")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""
Simple build script for uv-k5-pager firmware.
Compiles all source files and links the firmware.
"""

import os
import sys
import subprocess
import shutil
from pathlib import Path

# Configuration
TARGET = "uv-k5-pager"
BUILD_DIR = "build"
CROSS = "arm-none-eabi-"
CC = CROSS + "gcc"
AS = CROSS + "gcc"
OBJCOPY = CROSS + "objcopy"
SIZE = CROSS + "size"

SRCS = [
    "startup/init.c",
    "driver/adc.c",
    "driver/bk1080.c",
    "driver/bk4819.c",
    "driver/eeprom.c",
    "driver/i2c.c",
    "driver/keyboard.c",
    "driver/spi.c",
    "driver/st7565.c",
    "driver/system.c",
    "driver/systick.c",
    "driver/uart.c",
    "src/alarm.c",
    "src/app.c",
    "src/audio.c",
    "src/battery.c",
    "src/channel.c",
    "src/channel_edit.c",
    "src/board.c",
    "src/console.c",
    "src/fm.c",
    "src/font.c",
    "src/gfx.c",
    "src/icons.c",
    "src/input.c",
    "src/main.c",
    "src/menu_pager.c",
    "src/radio.c",
    "src/settings.c",
    "src/settings_pager.c",
    "src/zvei.c",
]

ASRCS = [
    "startup/start.S",
]

INC = [
    "-I.",
    "-Isrc",
    "-Iexternal/CMSIS/Core/Include",
    "-Iexternal/CMSIS/Device/ARMCM0/Include",
]

CFLAGS = [
    "-mcpu=cortex-m0",
    "-mthumb",
    "-std=c2x",
    "-Oz",
    "-g",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-fshort-enums",
    "-fno-delete-null-pointer-checks",
    "-fno-asynchronous-unwind-tables",
    "-fno-unwind-tables",
    "-Wl,--gc-sections,-Map," + BUILD_DIR + "/$(target).map",
]

LDFLAGS = [
    "-T", "firmware.ld",
    "-Wl,--gc-sections,-Map," + BUILD_DIR + "/" + TARGET + ".map",
]

def run_cmd(cmd):
    """Run command and return exit code."""
    print(f"Running: {' '.join(cmd)}")
    result = subprocess.run(cmd, cwd=".")
    return result.returncode

def compile_source(src_file):
    """Compile a single source file."""
    obj_file = os.path.join(BUILD_DIR, src_file.replace('/', '_').replace('.c', '.o'))
    obj_file = os.path.join(BUILD_DIR, Path(src_file).stem + ".o")

    # Create directory if needed
    obj_dir = os.path.dirname(obj_file)
    if obj_dir:
        os.makedirs(obj_dir, exist_ok=True)

    cmd = [CC] + CFLAGS + INC + ["-c", src_file, "-o", obj_file]
    return run_cmd(cmd), obj_file

def compile_asm(src_file):
    """Compile assembly file."""
    obj_file = os.path.join(BUILD_DIR, Path(src_file).stem + ".o")

    # Create directory if needed
    obj_dir = os.path.dirname(obj_file)
    if obj_dir:
        os.makedirs(obj_dir, exist_ok=True)

    cmd = [AS] + CFLAGS + INC + ["-c", src_file, "-o", obj_file]
    return run_cmd(cmd), obj_file

def main():
    # Create build directory
    os.makedirs(BUILD_DIR, exist_ok=True)

    print(f"Building {TARGET}...")

    # Compile C sources
    obj_files = []
    for src in SRCS:
        ret, obj = compile_source(src)
        if ret != 0:
            print(f"ERROR: Failed to compile {src}")
            return 1
        obj_files.append(obj)

    # Compile assembly sources
    for src in ASRCS:
        ret, obj = compile_asm(src)
        if ret != 0:
            print(f"ERROR: Failed to compile {src}")
            return 1
        obj_files.append(obj)

    # Link
    elf_file = os.path.join(BUILD_DIR, TARGET + ".elf")
    bin_file = os.path.join(BUILD_DIR, TARGET + ".bin")

    cmd = [CC] + CFLAGS + LDFLAGS + obj_files + ["-o", elf_file]
    print(f"Linking {elf_file}...")
    if run_cmd(cmd) != 0:
        print("ERROR: Linking failed")
        return 1

    # Generate binary
    cmd = [OBJCOPY, "-O", "binary", elf_file, bin_file]
    print(f"Generating {bin_file}...")
    if run_cmd(cmd) != 0:
        print("ERROR: Binary generation failed")
        return 1

    # Show size
    cmd = [SIZE, elf_file]
    run_cmd(cmd)

    # Get file size
    if os.path.exists(bin_file):
        size = os.path.getsize(bin_file)
        print(f"\nFirmware size: {size} bytes")

        # Check against typical limits
        if size > 0xF000:  # 60 KB application area (see linker script)
            print("WARNING: Firmware larger than 60 KB")

        return 0
    else:
        print("ERROR: Binary file was not created")
        return 1

if __name__ == "__main__":
    sys.exit(main())

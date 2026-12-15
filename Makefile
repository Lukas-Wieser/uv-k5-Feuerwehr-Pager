# uv-k5-pager - minimal pager firmware for the Quansheng UV-K5 (DP32G030)

TARGET    ?= uv-k5-pager
VERSION   ?= 0.1.0
BUILD_ID  ?= $(shell git describe --always --dirty 2>/dev/null || echo dev)
BUILD     := build

CROSS     := arm-none-eabi-
CC        := $(CROSS)gcc
AS        := $(CROSS)gcc
OBJCOPY   := $(CROSS)objcopy
SIZE      := $(CROSS)size
PYTHON    ?= python3

SRCS := \
	startup/init.c \
	driver/adc.c \
	driver/bk1080.c \
	driver/bk4819.c \
	driver/eeprom.c \
	driver/i2c.c \
	driver/keyboard.c \
	driver/spi.c \
	driver/st7565.c \
	driver/system.c \
	driver/systick.c \
	driver/uart.c \
	src/alarm.c \
	src/app.c \
	src/audio.c \
	src/battery.c \
	src/channel.c \
	src/channel_edit.c \
	src/board.c \
	src/console.c \
	src/fm.c \
	src/font.c \
	src/gfx.c \
	src/icons.c \
	src/input.c \
	src/main.c \
	src/menu_pager.c \
	src/radio.c \
	src/settings.c \
	src/settings_pager.c \
	src/zvei.c

ASRCS := startup/start.S

OBJS := $(ASRCS:%.S=$(BUILD)/%.o) $(SRCS:%.c=$(BUILD)/%.o)
DEPS := $(OBJS:.o=.d)

INC := -I . -I src \
	-I external/CMSIS/Core/Include \
	-I external/CMSIS/Device/ARMCM0/Include

CFLAGS  := -mcpu=cortex-m0 -mthumb -std=c2x -Oz -g \
	-Wall -Wextra -Werror \
	-fshort-enums -fno-delete-null-pointer-checks \
	-ffunction-sections -fdata-sections \
	-MMD $(INC)
ASFLAGS := -mcpu=cortex-m0 -mthumb -c $(INC)
LDFLAGS := -mcpu=cortex-m0 -mthumb -nostartfiles --specs=nano.specs \
	-Wl,-T,firmware.ld -Wl,--gc-sections -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--no-wchar-size-warning -z noexecstack

.PHONY: all clean

all: $(BUILD)/$(TARGET).packed.bin
	@$(SIZE) $(BUILD)/$(TARGET).elf

$(BUILD)/version.h: FORCE
	@mkdir -p $(@D)
	@printf '#define VERSION_STRING "%s"\n#define BUILD_ID "%s"\n' '$(VERSION)' '$(BUILD_ID)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@; rm -f $@.tmp

$(BUILD)/$(TARGET).elf: $(OBJS)
	@echo LD $@
	@$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	@$(OBJCOPY) -O binary $< $@

# Packed image for the stock bootloader / web flashers (obfuscated + CRC).
$(BUILD)/$(TARGET).packed.bin: $(BUILD)/$(TARGET).bin
	@echo PACK $@
	@$(PYTHON) tools/fw-pack.py $< K5MIN $(VERSION) $@

$(BUILD)/%.o: %.c $(BUILD)/version.h
	@mkdir -p $(@D)
	@echo CC $<
	@$(CC) $(CFLAGS) -I $(BUILD) -c $< -o $@

$(BUILD)/%.o: %.S
	@mkdir -p $(@D)
	@echo AS $<
	@$(AS) $(ASFLAGS) $< -o $@

clean:
	rm -rf $(BUILD)

FORCE:

-include $(DEPS)

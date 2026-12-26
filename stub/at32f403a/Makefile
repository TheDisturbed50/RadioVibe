# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
# The AT32F403A flash stub (docs/spec/stub-at32f403a.md): one image for every AT32F403A radio behind a vendor
# bootloader whose host link is a USART. No board code: it keeps the pin levels the firmware left, takes the USART from
# the entry registers and the bootloader's end from a CONFIG record. The protocol engine is shared (stub/common).
#
#   make -C stub/at32f403a                build/stub-at32f403a/a4stub.bin
#   make -C stub/at32f403a BUILD=DIR      elsewhere
#   make -C stub/at32f403a check          build, then fail if the copy embedded in stub/f4stub.py differs
ROOT := ../..
TP_ROOT := $(ROOT)
include $(ROOT)/platform/third_party.mk
$(TP_CHECK)
ARM_GCC_PIN := $(shell $(ROOT)/tools/platform_toolchain.sh at32f403a version 2>/dev/null)
ARM_GCC_DIR ?= $(or $(firstword $(wildcard $(HOME)/opt/arm-gnu-toolchain-$(ARM_GCC_PIN)-*-arm-none-eabi/bin/)),$(lastword $(sort $(wildcard $(HOME)/opt/arm-gnu-toolchain-*-arm-none-eabi/bin/))),/usr/bin/)
CROSS ?= $(ARM_GCC_DIR)arm-none-eabi-
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
BUILD ?= $(ROOT)/build/stub-at32f403a

NO_CRC_OPT := $(shell $(CC) -fno-optimize-crc -E -x c /dev/null > /dev/null 2>&1 && echo -fno-optimize-crc)
# No SPI flash of either kind: the engine without its NOR commands, with LZ4 on READ (stubeng.h)
ENGINE_OPTS := -DSTUBENG_NO_NOR -DSTUBENG_LZ4
CFLAGS := $(ENGINE_OPTS) -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os $(NO_CRC_OPT) -flto -std=gnu11 -ffreestanding -fno-builtin -ffunction-sections \
	-fdata-sections -fno-common -Wall -Wextra -Wshadow -Wstrict-prototypes \
	-I. -I../common -I$(ROOT)/core -I$(ROOT)/platform/at32f403a $(call TP_INCLUDES,-I$(ROOT)/third_party/cmsis-core/Include) \
	$(TP_PREFIX_MAP)
LDFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -flto -nostdlib -nostartfiles -Wl,--gc-sections -T a4stub.ld \
	-Wl,-Map=$(BUILD)/a4stub.map -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments

SRC := a4stub_main.c stubeng.c a4stub_board.c a4stub_uart.c a4stub_flash.c cps_lz4.c
OBJ := $(patsubst %.c,$(BUILD)/%.o,$(SRC))
vpath stubeng.c ../common
vpath cps_lz4.c $(ROOT)/core/cps

all: $(BUILD)/a4stub.bin

$(BUILD)/%.o: %.c ../common/stubeng.h $(ROOT)/core/cps/cps_lz4.h a4stub.h a4stub_header.h a4stub_uart.h a4stub_flash.h Makefile
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/a4stub.elf: $(OBJ) a4stub.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJ) -lgcc

$(BUILD)/a4stub.bin: $(BUILD)/a4stub.elf
	$(OBJCOPY) -O binary -j .image $< $@
	@echo "stub image $@: $$(wc -c < $@ | tr -d ' ') bytes (at most 8192)"

check: $(BUILD)/a4stub.bin
	@python3 ../f4stub.py --check-embedded $< > /dev/null || \
		{ echo "the copy embedded in stub/f4stub.py differs from $<: python3 stub/f4stub.py --embed $<"; exit 1; }

clean:
	rm -rf $(BUILD)

.PHONY: all check clean

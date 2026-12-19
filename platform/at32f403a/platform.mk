# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# AT32F403A: arm-none-eabi GCC, Cortex-M4F hard float, register-level platform code (at32f403a.h) + CMSIS core,
# FreeRTOS CM4F port. No USB device glue yet (config.mk)
# The pinned release in ~/opt (platform.toml [toolchain] version), else the last one there by name,
# else /usr/bin
ARM_GCC_PIN := $(shell tools/platform_toolchain.sh at32f403a version 2>/dev/null)
ARM_GCC_DIR ?= $(or $(firstword $(wildcard $(HOME)/opt/arm-gnu-toolchain-$(ARM_GCC_PIN)-*-arm-none-eabi/bin/)),$(lastword $(sort $(wildcard $(HOME)/opt/arm-gnu-toolchain-*-arm-none-eabi/bin/))),/usr/bin/)
CROSS ?= $(ARM_GCC_DIR)arm-none-eabi-
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE := $(CROSS)size

CPUFLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
# Bytes a task's stack holds beyond its call chain (make stack-check): as on the STM32F4 (platform/stm32f4/platform.mk)
STACK_OVERHEAD := 208

CMSIS_CORE := third_party/cmsis-core
RTOS := third_party/FreeRTOS-Kernel

# The board's part (board.mk MCU)
ifeq ($(MCU),at32f403a)
else
$(error boards/$(BOARD)/board.mk: MCU must name a supported part (at32f403a), not "$(MCU)")
endif
$(if $(APP_BASE),,$(error boards/$(BOARD)/board.mk: APP_BASE, the image address, is missing))
$(if $(filter y,$(CONFIG_USB)),$(error boards/$(BOARD): CONFIG_USB=y, but the AT32F403A platform has no USB glue yet))
LDSCRIPT ?= boards/$(BOARD)/memory.ld

# platform/cortexm: the shared Cortex-M crash log (crash_cm.c)
PLATFORM_DIRS := platform/at32f403a platform/cortexm
PLATFORM_INC := -I$(CMSIS_CORE)/Include -I$(RTOS)/include -I$(RTOS)/portable/GCC/ARM_CM4F

PLATFORM_3P_SRC := $(RTOS)/tasks.c $(RTOS)/queue.c $(RTOS)/list.c $(RTOS)/timers.c $(RTOS)/event_groups.c \
	$(RTOS)/portable/GCC/ARM_CM4F/port.c $(RTOS)/portable/MemMang/heap_4.c

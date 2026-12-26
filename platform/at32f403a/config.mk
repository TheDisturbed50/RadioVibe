# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# AT32F403A feature defaults, read after the board's config.mk (a board's ?= wins) and before config/features.mk.
# The 16x32 font is for panels 240 px and wider
CONFIG_FONT_XL ?= n
# Link time optimization on our sources
LTO ?= 1
# The flash stub (stub/at32f403a, docs/spec/stub-at32f403a.md) is entered from the running firmware over the host
# link's USART: on by default where the host link is (config/features.mk)
# The USB device glue isn't written for this part (its FS core is the F103's, with the packet buffer moved to
# 0x40007800 and an internal D+ pull-up); a board with USB data needs it written first
CONFIG_USB ?= n

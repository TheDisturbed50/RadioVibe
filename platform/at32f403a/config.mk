# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# AT32F403A feature defaults, read after the board's config.mk (a board's ?= wins) and before config/features.mk.
# The 16x32 font is for panels 240 px and wider
CONFIG_FONT_XL ?= n
# Link time optimization on our sources
LTO ?= 1
# No flash stub on this platform yet (platform.toml stubs): the vendor bootloader's update mode writes the image
CONFIG_STUB_ENTRY ?= n
# The USB device glue isn't written for this part (its FS core is the F103's, with the packet buffer moved to
# 0x40007800 and an internal D+ pull-up); the first radio on it, the HA2, doesn't use USB data
CONFIG_USB ?= n

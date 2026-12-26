// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// AT32F403A internal flash erase and program for the flash stub (a4stub_flash.c). The protocol engine
// (stub/common/stubeng.c) has already applied the safety rules; these functions only drive the controller.
#ifndef A4STUB_FLASH_H
#define A4STUB_FLASH_H

#include <stdbool.h>
#include <stdint.h>

void a4flash_init(uint16_t flash_kb);
// Erase the 4 KB at addr (a sector of the engine's map: two of the part's 2 KB sectors)
bool a4flash_erase(uint32_t addr);
// Program n words at addr (each as two halfwords), each one read back
bool a4flash_program(uint32_t addr, const uint32_t *words, uint32_t n);

#endif

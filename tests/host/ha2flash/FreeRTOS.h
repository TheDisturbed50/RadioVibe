// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// ha2FlashTest: the scheduler as flash_ha2.c asks after it, never running
#ifndef FREERTOS_H
#define FREERTOS_H
#define taskSCHEDULER_RUNNING 2
static inline int xTaskGetSchedulerState(void) { return 1; }
static inline void vTaskDelay(unsigned t) { (void)t; }
#endif

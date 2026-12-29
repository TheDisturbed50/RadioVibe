// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The radio core tests without the APRS engine: Tools > APRS's settings don't exist (ui_svc_aprs.c has them; the
// firmware's weak stand-ins are in ui_svc_stub.c, which these tests don't link)
#include <stdint.h>
#include <stdbool.h>
#include "ui/ui_svc.h"

int32_t ui_svc_aprs_setting_get(uint8_t id) { (void)id; return INT32_MIN; }
bool ui_svc_aprs_setting_set(uint8_t id, int32_t value) { (void)id; (void)value; return false; }

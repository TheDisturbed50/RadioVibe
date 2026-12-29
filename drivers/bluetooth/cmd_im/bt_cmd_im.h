// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The "+IM_" command set (bt_im.h, docs/spec/bluetooth.md 2.3): a board whose module speaks it lists
// drivers/bluetooth/cmd_im in its board.mk and names it in its port (bt_port_t cmdset)
#ifndef BT_CMD_IM_H
#define BT_CMD_IM_H

#include "bluetooth/bt_cmdset.h"

extern const bt_cmdset_t bt_cmdset_im;

#endif

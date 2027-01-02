// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The debug report's settings lines: units, the unset mark, the time zone
import { test } from "node:test";
import assert from "node:assert/strict";
import { settingText } from "../radiovibe/debuglink.js";

test("a setting's value reads as the radio shows it", () => {
	const tz = { type: "number", min: -48, max: 56, step: 1, name: "Time zone" };
	assert.equal(settingText({ ...tz, value: -36 }), "UTC-9:00");
	assert.equal(settingText({ ...tz, value: 22 }), "UTC+5:30");
	assert.equal(settingText({ ...tz, value: 0 }), "UTC+0:00");
	assert.equal(settingText({ type: "number", min: -500, max: 9999, value: -2147483648, unit: " m" }), "not set");
	assert.equal(settingText({ type: "number", min: 100, max: 2000, value: 600, unit: " ms" }), "600 ms");
	assert.equal(settingText({ type: "list", value: 1, choices: [[0, "Off"], [1, "Low"]] }), "Low");
});

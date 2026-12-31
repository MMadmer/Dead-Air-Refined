// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What a person holds, wears or presses, and how soon the game hears of it (docs/dead-air/DEVICES.md).
namespace xray::devices
{
// Into the log, for the console.
void tell_attached();
// For the report of a failure, once a second: without the names, which may hold their owner's.
void report_attached();
} // namespace xray::devices

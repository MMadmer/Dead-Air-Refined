// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Threading/OwnThread.h"

namespace xray::devices
{
class KeyTimes;

// Listens to the keyboard itself, beside the window, for the time of every key. Where the window system tells that time by
// itself there is nothing to listen to, and no thread.
[[nodiscard]] Threading::OwnThread listen_to_keys(KeyTimes& times);
} // namespace xray::devices

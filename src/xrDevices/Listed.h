// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"
#include "xrCore/xr_types.h"

namespace xray::devices
{
// A device that is attached, for whoever asks.
struct Listed
{
    pcstr kind; // "keyboard", "mouse", "gamepad", "sound output"
    xr_string name; // the device's own. Its owner may be named in it: a report that leaves the computer goes without it
    xr_string state; // what is known of it besides, in few words that name nobody
    bool used{};
    float rate{}; // readings a second, 0: it is heard when it speaks
    u32 events{}; // heard in the last seconds, and how old they were on average and at most, in milliseconds
    float age{}, oldest{};
};
} // namespace xray::devices

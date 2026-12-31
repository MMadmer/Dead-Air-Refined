// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xrDevices/Platform/KeyListener.h"

// X11 and Wayland say the time of a key to the millisecond.
Threading::OwnThread xray::devices::listen_to_keys(KeyTimes&) { return {}; }

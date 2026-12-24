// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The game to the servers it asks: one name in every request, and how long each service waits.

#include "xrNet/Client.h"

#include "xrCore/ProductVersion.h"

inline std::string GameAgent() { return std::string("Dead Air Refined/") + DeadAirRefined::Version; }

inline Net::Client GameClient(const Net::Timeouts& timeouts) { return Net::Client({{.agent = GameAgent(), .timeouts = timeouts}}); }

// Releases of modules, the mod catalog, VirusTotal and the review inbox.
inline constexpr Net::Timeouts ModTimeouts{std::chrono::seconds(5), std::chrono::seconds(10), std::chrono::seconds(15), std::chrono::seconds(60)};

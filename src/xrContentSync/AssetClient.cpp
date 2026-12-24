// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "AssetClient.h"

Net::Client AssetClient()
{
    using namespace std::chrono_literals;
    // The last is silence, not total time: a large asset on a slow line takes an hour, two minutes without a single byte is a dead
    // connection.
    return Net::Client({{.agent = "DeadAirRefined/1.0", .timeouts = {10s, 15s, 30s, 120s}}});
}

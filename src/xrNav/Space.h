// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a creature finds its way: the nodes of a level for what walks. Every space numbers its places by itself and is
// asked once for a whole way, never once a place.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

namespace Nav
{
struct Query
{
    static constexpr u32 AllowedVisits = 65500;

    u32 from;
    u32 to;
    u32 links{}; // the kinds of a level's links it may go by, a bit each; without them it goes by neighbours alone
    u32 visits{AllowedVisits}; // of a goal nobody reaches the search would see the whole space
};

class Space
{
public:
    virtual ~Space() = default;
    // The places from the first to the last, both among them. `way` is left as it was when none leads there. Asked from
    // any worker, several at a time.
    virtual bool search(const Query& query, xr_vector<u32>& way) const = 0;
};
} // namespace Nav

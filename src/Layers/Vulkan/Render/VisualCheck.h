// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/FMesh.hpp"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <optional>
#include <span>

class IReader;

namespace xray::render
{
// What the visuals of a file are loaded against: everything they name by a number.
struct VisualTables
{
    struct Geometry
    {
        xr_vector<u32> vertices, indices; // how many every buffer holds
    };

    u32 shaders{};
    u32 visuals{}; // those that may be a child
    Geometry geometry;
    std::optional<Geometry> fast;
    std::span<const FSlideWindowItem> windows; // of the trees
};

// Whether a static visual can be loaded and drawn: its loader and the renderer take the ids, the ranges and the counts it
// states as they are. `why` goes on after the visual's name: "names shader 7 of 3".
bool sound_visual(IReader& visual, const VisualTables& tables, xr_string& why);
// The same for a visual that is a file of its own: it may bring its vertices and its parts with it.
bool sound_visual_file(IReader& visual, const VisualTables& tables, xr_string& why);
// Whether level.details can be loaded: at most `most` models, each whole, and a slot for every place of its grid. `why`
// goes on after the file's name.
bool sound_details(IReader& details, u32 most, xr_string& why);
} // namespace xray::render

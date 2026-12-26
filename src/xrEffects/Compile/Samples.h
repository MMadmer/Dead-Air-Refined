// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Files an effect reads numbers from: pictures (.tga), fields of directions (.fga) and models (.ogf).
#pragma once

#include "xrCore/xrCore.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace effects
{
struct Samples
{
    static constexpr size_t most = 1u << 19; // numbers

    std::array<u32, 3> size{1, 1, 1};
    u32 width = 0; // numbers of a sample
    Fvector least{}, greatest{}; // where a field lies
    std::vector<float> numbers;  // the first number of all samples, x before y before z, then the second of all

    u32 count() const { return size[0] * size[1] * size[2]; }
};

// Four numbers from 0 to 1 for a point, the upper row first.
std::optional<Samples> read_picture(std::string_view file, std::string& why);
// The text of numbers most programs write such fields as: sizes, the box, then a direction for each point.
std::optional<Samples> read_field(std::string_view file, std::string& why);
// Points strewn evenly over the surface of a model at rest, each a place and the way out.
std::optional<Samples> read_surface(std::string_view file, std::string& why);
} // namespace effects

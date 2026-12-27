// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A part of the day, from one hour until another: over midnight when it ends at an earlier hour than it begins.
#pragma once

#include "xrNet/Text.h"

#include <cmath>
#include <optional>
#include <string_view>

struct HourRange
{
    static constexpr float day = 24;

    float from{};
    float until{day};

    // Equal ends are the whole day.
    bool holds(const float hour) const
    {
        if (from == until)
            return true;
        return from < until ? hour >= from && hour < until : hour >= from || hour < until;
    }

    // The number of the round an hour belongs to, the hours counted from the beginning of the game's time. A night over
    // midnight is one round.
    u32 round_of(const double hours) const { return u32(s64(std::floor((hours - from) / day))); }

    // "21-5", "5.5-19"; nothing for any other text.
    static std::optional<HourRange> read(const std::string_view text)
    {
        const size_t dash = text.find('-');
        HourRange range;
        if (dash == text.npos || !Net::ReadNumber(text.substr(0, dash), range.from) ||
            !Net::ReadNumber(text.substr(dash + 1), range.until))
            return {};
        const auto is_hour = [](const float hour) { return hour >= 0 && hour <= day; };
        return is_hour(range.from) && is_hour(range.until) ? std::optional(range) : std::nullopt;
    }
};

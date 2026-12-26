// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where effects play, as far as their particles ask about it, and what they tell in return.
#pragma once

#include "Functions.h"

#include <vector>

namespace effects
{
struct World
{
    virtual ~World() = default;
    // ray(from, to): six columns are asked with, nine are answered: hit, share, position, normal, material.
    virtual void cast(const Question& question) const = 0;
    // wind_at(position)
    virtual void feel_wind(const Question& question) const = 0;
};

struct EventRows
{
    u32 width = 0;
    u32 count = 0;
    std::vector<float> numbers; // `width` of one event, then those of the next

    void clear()
    {
        count = 0;
        numbers.clear();
    }
    void append(const EventRows& other)
    {
        width = std::max(width, other.width);
        count += other.count;
        numbers.insert(numbers.end(), other.numbers.begin(), other.numbers.end());
    }
};

struct Played
{
    u32 child;         // of Effect::children
    float numbers[11]; // a place, a rotation, a velocity, a size
};

struct Teller
{
    std::vector<EventRows> events; // by their number in the emitter
    std::vector<Played> played;
};
} // namespace effects

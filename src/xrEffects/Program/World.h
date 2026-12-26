// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where effects play, as far as their particles ask about it, and what they tell in return.
#pragma once

#include "Functions.h"

#include <atomic>
#include <vector>

namespace effects
{
// A thing effects are on: a creature, a car, whatever has a shape of its own. It is asked while it stands still.
struct Body
{
    virtual ~Body() = default;
    // on_body(pick): three numbers from 0 to 1 are a place on its surface, the same one for as long as it lives. A position,
    // the way out of it and its velocity are answered.
    virtual void feel(const Question& question) const = 0;
};

struct World
{
    virtual ~World() = default;
    // ray(from, to, objects): seven columns are asked with, nine are answered: hit, share, position, normal, material.
    virtual void cast(const Question& question) const = 0;
    // wind_at(position): what the weather blows there.
    virtual void feel_wind(const Question& question) const = 0;
    // How much of the wind reaches a point, 0..1.
    virtual float exposure(const Fvector& point) const = 0;
    // stir_at(position): what moves the air there besides, as a blast or a rotor does.
    virtual void feel_stir(const Question& question) const = 0;
    // is_stirred(position, radius)
    virtual void ask_stirred(const Question& question) const = 0;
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
    enum class Deed : u32
    {
        Begins,
        Follows, // the particle
        Ends,
    } deed;
    u32 which;         // of Effect::children for one that begins, else what `play` answered
    u32 ticket;        // what it answers, 0 when nobody reads it
    float numbers[12]; // a place, a rotation, a velocity, a size, and 1 for one that repeats
};

struct Teller
{
    std::vector<EventRows> events; // by their number in the emitter
    std::vector<Played> played;
    std::atomic<u32>* tickets = nullptr;
};
} // namespace effects

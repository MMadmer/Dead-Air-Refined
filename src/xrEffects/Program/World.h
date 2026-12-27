// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where effects play, as far as their particles ask about it, and what they tell in return.
#pragma once

#include "Functions.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <span>
#include <vector>

namespace effects
{
// A thing effects are on: a creature, a car, whatever has a shape of its own. It is asked while it stands still.
struct Body
{
    virtual ~Body() = default;
    // on_body(pick): each number from 0 to 1 is a place on its surface, the same one for as long as it lives. A position, the
    // way out of it and its velocity are answered.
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
    // rain_at(position): what falls there now, 0..1, as much of it as the roofs let through.
    virtual void feel_rain(const Question& question) const { leave_unanswered(question); }

    // cell.in_level: which cells of a box something of the level itself goes through. The box is told by what takes a place in
    // cells into the world. The bits, clear beforehand, lie in rows along x of whole words, those along y behind one another.
    virtual void find_solid(const Fmatrix& place, const std::array<u32, 3>& cells, std::span<u32> bits) const = 0;

    // What crowds ask. A world without a ground to walk on answers with nothing.
    // node_at(position, node): the ground somebody stands on, the piece of it he stood on last being known (0 when it is not):
    // the number of the piece, where he stands on it, which way it faces, and whether that is where he wanted to be: who runs
    // into a wall is put before it.
    virtual void find_node(const Question& question) const { leave_unanswered(question); }
    // way_to(goal, position, node): which way to go from a place to a goal, and how many metres are left; below 0 when no way
    // is known.
    virtual void lead(const Question& question) const { leave_unanswered(question); }
    // crowding(position, radius): the way out of the bodies the game tells of, the longer the deeper one is in them.
    virtual void feel_crowding(const Question& question) const { leave_unanswered(question); }
    // along(lane, distance, choice): the place on a lane so many metres from its beginning, the way it goes there, its length,
    // the lane behind it, by the choice when there are several, and whether that one is open.
    virtual void go_along(const Question& question) const { leave_unanswered(question); }
    // nearest_lane(kind, position, radius): the number of the lane, 0 for none, and how far along it that is.
    virtual void find_lane(const Question& question) const { leave_unanswered(question); }
    // take_place(kind, position, radius): the number of the nearest free place of a kind, now taken; 0 for none.
    virtual void take_place(const Question& question) const { leave_unanswered(question); }
    // hold_place(place): whether it is still his, where it is and which way one is turned there. A place nobody has held for
    // some seconds is free again.
    virtual void hold_place(const Question& question) const { leave_unanswered(question); }
    // leave_place(place)
    virtual void leave_place(const Question&) const {}

protected:
    static void leave_unanswered(const Question& question)
    {
        for (u32 i = 0; i < question.answer_count; ++i)
            if (question.answers[i])
                std::fill_n(question.answers[i], question.lanes, 0.f);
    }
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
    static constexpr u32 sound = 1u << 31; // goes with the number of one that begins when it is of Effect::sounds

    u32 which;         // of Effect::children for one that begins, else what `play` answered
    u32 ticket;        // what it answers, 0 when nobody reads it
    // A place, a rotation, a velocity, a size (a sound's volume), 1 for one that repeats, a sound's pitch, and what is given to
    // the effect's own numbers: Effect::Child::gives.
    static constexpr u32 most_given = 4;
    float numbers[13 + most_given];
};

struct Teller
{
    std::vector<EventRows> events; // by their number in the emitter
    std::vector<Played> played;
    std::atomic<u32>* tickets = nullptr;
};
} // namespace effects

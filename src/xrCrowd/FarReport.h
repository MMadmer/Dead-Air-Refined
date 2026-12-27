// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the simulation tells of those who are too far away to be objects of the game (docs/dead-air/EFFECTS.md, "Life beyond
// the online radius"). Values alone, and no word by which anything could be told back.
#pragma once

#include "xrNav/Floor.h"

#include <array>
#include <span>
#include <type_traits>

namespace crowd::far_life
{
constexpr u16 no_one = 0xffff;

enum class Kind : u8
{
    Person,
    Beast
};

// The stretch between two points of the simulation's graph that a squad goes along. One that rests has the first alone.
struct Leg
{
    Fvector at{}, to{};
    u32 at_node = Nav::Floor::None, to_node = Nav::Floor::None;
    float length = 0, walked = 0; // metres, as the simulation counts them
    float pace = 0;               // of them in a second of the player's

    bool rests() const { return pace <= 0 || length <= 0; }
};

// A squad, or one who is alone.
struct Report
{
    u16 id = no_one;
    u8 members = 0;
    Kind kind = Kind::Person;
    bool is_here = false; // alive and on the level that is up
    bool is_online = false;
    Leg leg;
};

enum class Pastime : u8
{
    Stands,
    Guards,
    Walks,
    Sits,
    Sleeps
};

struct Member
{
    u16 id = no_one;
    Pastime pastime = Pastime::Stands;
    Fvector appears{}; // where he will stand as he becomes an object
    u32 node = Nav::Floor::None;
    float yaw = 0;
    bool keeps_dark = false; // he lights no torch where he is
};

struct Look
{
    shared_str visual, weapon; // the weapon's model, in the hands
    u8 weapon_slot = 0;        // of the animations; 0 for empty hands
    std::array<shared_str, 2> grip; // the bones of the hands it lies in, the one it is held by first
    Fmatrix weapon_place{Fidentity}; // in them
    bool may_have_torch = false;
    // Metres in a second, as the animations are made for. There is no stride for those who only walk and run.
    float walk = 0, stride = 0, run = 0;
};

static_assert(std::is_trivially_copyable_v<Report> && std::is_trivially_copyable_v<Member>);

class Source
{
public:
    virtual ~Source() = default;

    // Looks at the next of all there are, no more than `most`, beginning after a number and after no_one from the first;
    // `after` is no_one again when there are no more. Answers how many squads of the level were among them.
    virtual u32 discover(u16& after, u32 most, std::span<u16> found) const = 0;
    // False when there is no such squad.
    virtual bool read(u16 id, Report& report) const = 0;
    // One who goes alone is his own; no_one when nobody living has the number.
    virtual u16 squad_of(u16 member) const = 0;
    virtual u32 members(u16 id, std::span<Member> found) const = 0;
    virtual Look look(u16 member) const = 0;
};
} // namespace crowd::far_life

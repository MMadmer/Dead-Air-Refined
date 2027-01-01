// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life of the world as the game may read it (docs/dead-air/LIFE.md): the last published state,
// which nobody changes. On the primary thread whoever likes asks here; a job is handed the pointer. All of it answers
// quietly while there is no life: no simulation is up, or its first state is still being made.
#pragma once

#include "xrLife/Reading.h"
#include "xrLife/Rules.h"
#include "xrLife/State.h"

#include <memory>

namespace LifeView
{
struct World
{
    std::shared_ptr<const life::State> state;
    std::shared_ptr<const life::Rules> rules;
    std::shared_ptr<const life::Map> map;

    explicit operator bool() const { return state != nullptr; }
};

[[nodiscard]] const World& Now();
// By src/xrGame/run/life_game.cpp alone. An empty one closes the view.
void Show(World world);

// The moment of the game's clock in the life's seconds, and back; never when there is no life.
[[nodiscard]] life::Time Moment();
[[nodiscard]] life::Time MomentOf(u64 game_time);
[[nodiscard]] u64 GameTimeOf(life::Time moment);

// Short questions the game asks often.
[[nodiscard]] const life::Person* Person(u16 object);
[[nodiscard]] const life::Company* Squad(u16 object);
[[nodiscard]] u16 Leader(u16 squad);                     // his object; 0xffff: nobody, or a squad the life does not know
[[nodiscard]] life::Index Place(u16 terrain);
[[nodiscard]] bool Truce(u16 squad, u16 other);           // the two do not shoot at each other now
[[nodiscard]] s32 Curve(u32 which);                      // life::Curves, thousandths; 1000 while there is no life
// The index of a good at the base there, thousandths; 1000 elsewhere
[[nodiscard]] s32 Supply(u16 terrain, u32 good);
[[nodiscard]] s64 Age();                                 // of the Zone, milliseconds

// While one stands, the old conditions of the age (level.get_start_time in a function of [life_zone] age_functions)
// read that of a region: the lines of births are asked with it (LIFE.md, 12), and with them whatever runs inside the
// birth.
class AgeOfRegion
{
public:
    explicit AgeOfRegion(life::Index region);
    ~AgeOfRegion();
    AgeOfRegion(const AgeOfRegion&) = delete;
    AgeOfRegion& operator=(const AgeOfRegion&) = delete;

private:
    life::Index m_before;
};
[[nodiscard]] s64 AgeAsked(); // of the region that stands, of the Zone without one; milliseconds
} // namespace LifeView

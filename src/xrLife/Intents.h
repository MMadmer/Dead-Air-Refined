// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the core wants done to the game. The bridge compares the object with what the intent names before it does
// anything; what no longer holds goes back as fact::Void.
#pragma once

#include "State.h"

#include <variant>

namespace life::intent
{
// What the game owns and both change goes by the difference, so that nothing the game did meanwhile is undone. `outright`
// it is the figure itself: a save of the first version said it so.

// Of a squad.
struct Go { Index goal = none; u8 outing = none8; };                 // it sets out: its fields and its first stretch
struct Stand { Index vertex = none; };                              // it has come to a point of its way
struct Arrive { Index place = none; Time until = 0; };
struct Ask {};                                                      // a script chooses its goal
// It leaves the Zone: released where nobody sees it; with a serial he alone
struct Leave {};
struct Merge { u16 into = 0xffff; };                                 // all of it goes over to another squad

// Of a person.
struct Do { u32 seat = ~0u; u8 activity = none8; Time from = 0, until = 0; };
struct Die { Cause cause = Cause::Unknown; u16 killer = 0xffff; Index vertex = none, place = none; bool body = true; };
struct Hurt { u8 health = 100; };                                    // written into the body of one who is not online
// To another squad; none: a new one of his own kind
struct Move { u16 squad = 0xffff; };
struct Turn { u8 community = none8; };                               // a new body of another community, the same person
struct Join { u8 community = none8; u16 squad = 0xffff; };
struct Rise { s32 rank = 0; bool kit = false, outright = false; }; // or with `kit` to what is worn by the rank he has
struct Purse { s32 money = 0; bool outright = false; };

// Of a beast's pack: how many are left of it.
struct Thin { u8 count = 0; Cause cause = Cause::Unknown; };

// Of nobody yet.
struct Bear // somebody is born by the lines of `place`, appears at `from` and walks there
{
    Index place = none, from = none;
    u8 community = none8, family = none8;
    u32 section = 0; // of State::text: this squad and no other (Bring, a succession)
    Time since = 0;  // when it became due
};

// Of a place.
struct Own { Index place = none; u8 community = none8; };
struct Supply { Index place = none; u8 good = 0; s32 index = whole; };
struct Stocked { Index place = none; u16 artefacts = 0; };
struct AskLines { Index place = none; };
struct Relate { u8 a = none8, b = none8; s16 value = 0; bool outright = false; };

// Near the player: something to perform (LIFE.md, 9).
enum class Act : u8
{
    Truce,
    TruceOver,
    Greet,
    Toll,
    Guest,
    Treat,
    HandOver,
    Assault,
    Release // of an act that ended
};
struct Perform { Act act = Act::Greet; u16 other = 0xffff; Time until = 0; Index place = none; s32 amount = 0; };

// Over the air: the number of a line of State::said
struct Say { u32 said = 0; };
struct OfferMade { u32 key = 0; };
struct OfferOver { u32 key = 0; };
struct Heard { Index vertex = none; u8 shooters = 0; bool beasts = false; }; // a round of a fight on the player's level
struct Wave { u8 packs = 0; Index level = none; };
// The clock was rebased: whoever shows the age reads it
struct AgeShown {};

using Any = std::variant<Go, Stand, Arrive, Ask, Leave, Merge, Do, Die, Hurt, Move, Turn, Join, Rise, Purse, Thin,
    Bear, Own, Supply, Stocked, AskLines, Relate, Perform, Say, OfferMade, OfferOver, Heard, Wave, AgeShown>;
} // namespace life::intent

namespace life
{
struct Intent
{
    u32 number = 0;
    Time time = 0;
    // Whom it is about, all of it compared before anything is done; 0xffff when it is about none.
    u16 object = 0xffff;
    u8 generation = 0;
    u8 spare = 0;
    Serial serial = nobody; // of a person
    u32 key = 0;            // of a company
    intent::Any what;
};
} // namespace life

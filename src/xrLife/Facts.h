// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the game tells the core. A fact has happened: nobody asks the core for leave. In the order of its report within
// one moment of the game. Objects are named by the server's numbers, places by Map's index.
#pragma once

#include "State.h"

#include <variant>

namespace life::fact
{
namespace Evidence // of a person: what holds him (LIFE.md, 5)
{
enum : u16
{
    SaysFixed = 1 << 0, SaysTethered = 1 << 1, SaysHousehold = 1 << 2, SaysFree = 1 << 3, // `life_class`
    Lame = 1 << 4,
    Serves = 1 << 5,   // trade, repair, treatment, a guide's dialogue, a mark on the map, an exclusive job
    Told = 1 << 6,     // has a story id, or a list, a task or a script asks for him
    Leads = 1 << 7,    // by his profile
    Placed = 1 << 8,   // `target_smart`
    Radio = 1 << 9,
    MayDie = 1 << 10,  // `life_may_die = true`
    MayNotDie = 1 << 11,
    Science = 1 << 12,
    Newborn = 1 << 13, // of a birth the core asked for
};
}

// Somebody living is there: at the composition, at a load, at a birth.
struct PersonHere
{
    u16 object = 0xffff, squad = 0xffff;
    u32 section = 0; // CRC
    u8 community = none8;
    u8 calling = none8; // evidence names one, else none
    u16 rank = 0;
    u8 health = 100;
    bool online = false;
    u16 evidence = 0;
    u32 purse = 0;
    Index home = none;
    s16 reputation = 0;
    s8 panic = 0;       // of the profile, -100 to 100
    u8 said_traits = 0; // a bit for each of `traits` that data state outright (`life_traits`)
    s8 traits[Limits::traits]{};
    xr_string name, profile;
    xr_string succession; // `life_succession`: the squad that comes for his role when he is killed; empty nobody
};

struct SquadHere
{
    u16 object = 0xffff;
    u32 section = 0; // CRC
    u8 community = none8, family = none8, kind = none8;
    u8 count = 0;    // of beasts; people come with PersonHere
    u8 strength = 0;
    Index vertex = none, place = none, goal = none;
    u16 flags = 0;   // Flags: Held, Asked, Protected, Foreign, Online, Player
    u32 answers = 0; // the intent whose birth it is
    Index home = none;
};

struct Gone { u16 object = 0xffff; };                 // released by whomever, a person or a squad
struct Died                                           // `squad` is his, of a beast the only thing known here
{
    u16 object = 0xffff, squad = 0xffff;
    u16 killer = 0xffff, killers = 0xffff; // who did it, and his squad; 0 the player
    Cause cause = Cause::Unknown;
    Index vertex = none, place = none;
    bool seen = false;
};
struct Fell // a death on the level of the player: who saw whose hand it was, and who saw no more than that he fell
{
    Died death;
    xr_vector<u16> deed, fall;
};
struct Pack { u16 squad = 0xffff; u8 count = 0; };                           // beasts living in it now
struct Held { u16 squad = 0xffff; bool held = true; Index goal = none; bool foreign = false; };
struct At { u16 squad = 0xffff; Index vertex = none; bool online = false; }; // of one the level moves or a script leads
struct Arrived { u16 squad = 0xffff; Index place = none; };
struct Cannot { u16 squad = 0xffff; Index place = none; };                   // go there
struct Chose { u16 squad = 0xffff; Index place = none; };                    // the answer of a script to Intent::Ask
struct Body { u16 object = 0xffff; u8 health = 100; };                        // read as he goes offline
struct Carries { u16 object = 0xffff; u32 loads[2]{}; };                      // Past::loads, counted from his things
struct Seated { u16 object = 0xffff; u32 seat = ~0u; u8 activity = none8; }; // what the job of an object is
struct Member { u16 object = 0xffff, squad = 0xffff; };                      // changed his squad; none: alone
struct Community { u16 object = 0xffff; u8 community = none8; };
struct Keep { u16 object = 0xffff; Freedom freedom = Freedom::Free; bool set = true; bool duty = false; };

struct Lines { Index place = none; bool open = true; xr_vector<u8> admitted; }; // communities, then families
struct Owner { Index place = none; u8 community = none8; };
struct PlaceMark { Index place = none; u8 flag = 0; bool set = false; };
struct Relations { u8 a = none8, b = none8; s16 value = 0; };

// By so much somebody else than the life has changed what he has and what he is worth; less than nothing: taken
struct Gained { u16 object = 0xffff; s32 money = 0, rank = 0; };

// Near the player: one company attacked another
struct Shot { u16 squad = 0xffff, at = 0xffff; };
struct Helped { u16 object = 0xffff; u16 by = 0xffff; };                     // 0xffff in `by` is the player
struct Found { u16 object = 0xffff; Index place = none; u16 artefacts = 1; }; // 0xffff in `object` is the player
// The player sold (more) or bought (less), thousandths
struct Traded { Index place = none; u8 good = 0; s32 loads = 0; };
// What it was for; the purses tell of the money themselves (Gained)
struct Paid { u16 object = 0xffff; u16 squad = 0xffff; s32 money = 0; bool toll = false; };

struct PlayerAt
{
    Index vertex = none, place = none, level = none;
    u8 community = none8, step = 0;
    bool asleep = false;
};
struct Emission { u8 hazard = 0; HazardPhase phase = HazardPhase::Quiet; Time hour = never; };
struct Speed { s32 speed = whole; };
struct Ceiling { s32 days = 0; };
struct AddAge { s32 thousandths = 0; };                                       // of days
struct Options { s32 people = whole, beasts = whole; };
struct Offered { u32 key = 0; bool taken = false, over = false, done = false; };
// The player came because of a call: he promised, or did it
struct Answer { u32 talk = 0; bool met = false; s32 money = 0; };
// The scripts of the game say what somebody meets with before the eyes of the player (Story::event).
struct Happened { xr_string event; Serial who = nobody, whom = nobody; u32 about = 0; s32 amount = 0; u8 is = 0; };
// By a module; `amount` goes into the entry: the CRC-32 of the name the module has for its kind.
struct Told { Index place = none; Serial who = nobody; u8 weight = 0; xr_string text; s32 amount = 0; };
// xms.life.order; no place: released
struct Order { u16 squad = 0xffff; Index place = none; Time until = 0; bool hold = false; u32 owner = 0; };
// `section` is an offset of State::text and filled in by the core out of `squad`, the section by its name.
struct Bring
{
    u32 section = 0;
    Index source = none, home = none;
    u8 community = none8, family = none8;
    xr_string squad;
};
// It was out of date, or nothing came of it: whom it was about chooses again, a birth goes back to its account.
struct Void { u32 intent = 0; Serial serial = nobody; u32 key = 0; };
// The new body of a person (intent::Turn)
struct Done { u32 intent = 0; Serial serial = nobody; u16 object = 0xffff; u32 section = 0; };

using Any = std::variant<PersonHere, SquadHere, Gone, Died, Pack, Held, At, Arrived, Cannot, Chose, Body, Seated,
    Member, Community, Keep, Lines, Owner, PlaceMark, Relations, Shot, Helped, Found, Traded, Paid, PlayerAt,
    Emission, Speed, Ceiling, AddAge, Options, Offered, Answer, Happened, Told, Order, Bring, Void, Done, Carries, Fell,
    Gained>; // a save names them by their place: a new one goes last
} // namespace life::fact

namespace life
{
struct Fact
{
    Time time = 0;
    fact::Any what;
};
} // namespace life

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life of the world: facts in, time on, intents out, a state published. It belongs to one thread at a time - the
// job of src/xrGame/run/life_game.cpp - and knows neither a script nor an object of the game.
#pragma once

#include "Facts.h"
#include "Intents.h"
#include "State.h"
#include "Team.h"

#include <memory>

namespace life
{
struct Beginning
{
    u64 seed = 0;
    s64 origin = 0;     // the engine's milliseconds at Time 0
    s64 start = 0;      // of the game, the engine's milliseconds
    Time now = 0;
    bool fresh = false; // a new game: the past of the world is as the data say
    s32 speed = whole, people = whole, beasts = whole;
};

class World
{
public:
    World(std::shared_ptr<const Rules> rules, std::shared_ptr<const Map> map);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // Makes the life out of who is there: `census` holds Options, SquadHere, PersonHere (after the squad), Lines,
    // Owner, PlaceMark, Relations and PlayerAt.
    void compose(const Beginning& beginning, std::span<const Fact> census, Team& team);
    // Goes on with a state out of a save. Records are held against who is there: who is missing has gone, who is new is
    // derived. Everybody the census does not name is let go without an entry in the journal.
    void resume(State&& saved, std::span<const Fact> census, Team& team);

    // Enters the facts, each at its time, and lets the life go on until `until`. A fact older than the present counts
    // as of now.
    void step(std::span<const Fact> facts, Time until, Team& team);
    // What modules wish from now on, in place of all they wished before. A world just made or resumed knows of none.
    void prefer(std::span<const Wish> wishes);

    // What came of it since the last call, in the order it came.
    void take(xr_vector<Intent>& intents);
    // The state as it is, for whoever reads. A copy made on this thread; a buffer nobody reads any more is used again.
    std::shared_ptr<const State> publish();

    [[nodiscard]] Time now() const;
    // The time of the first dated event; never when there is none.
    [[nodiscard]] Time next() const;
    [[nodiscard]] const Rules& rules() const;
    [[nodiscard]] const Map& map() const;
    // Says what is wrong with the state; empty when nothing is. For tests and the command life_check.
    [[nodiscard]] xr_vector<xr_string> check() const;

private:
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};

// What must hold of a published state, one line for each fault, and which outings its frame leaves open to a company, a
// bit for each row: the commands life_check and life_why ask outside the job, on the primary thread. `awaited` are the
// numbers of intents that still wait to be carried out, sorted.
[[nodiscard]] xr_vector<xr_string> check(const State& state, const Rules& rules, const Map& map,
    std::span<const u32> awaited = {});
[[nodiscard]] u32 admitted(const State& state, const Rules& rules, const Map& map, Index company);

// How two states differ is asked by one number: every lasting table, in order, padding excluded.
[[nodiscard]] u64 hash(const State& state);
} // namespace life

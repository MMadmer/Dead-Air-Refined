// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the figures of far squads are. The simulation has a squad on a stretch between two points; its figures go over the
// ground there as fast as it does, and are back at the place it is really at by the time the player is near enough for it to
// become real. All of it is worked out from what was read, and nothing of it is told to anybody.
#pragma once

#include "FarRoutes.h"
#include "FarRules.h"
#include "FarSight.h"
#include "xrCore/_fbox.h"

namespace crowd::far_life
{
constexpr u32 most_members = 12;

// A member, and where his figure is.
struct Walker
{
    Member member;
    Fvector aside{}; // of those who rest at one place, each beside the others
    Fvector place{};
    u32 node = Nav::Floor::None;
    float yaw = 0, speed = 0;
    bool is_placed = false;
    // The way round what is between him and the place he is wanted at.
    RoutePtr round;
    float gone = 0;  // along it
    float stuck = 0; // seconds
    bool seeks = false; // he waits for the way to there
    Fvector there{};
    u32 there_node = Nav::Floor::None;
};

struct Squad
{
    Report report;
    double read_at = 0; // when the simulation was where the report says
    RoutePtr route, before; // of its leg and of the one it has just been on
    float before_length = 0;
    float along = 0;  // metres of the simulation's from where the leg begins, on the leg before it when less than none
    float cruise = 0; // the pace it goes at or went at
    float speed = 0;  // of its figures over the ground now
    bool is_due = false; // it may become real any moment: everybody to the place he will be at
    u32 jumps = 0;       // how often it was put somewhere else
    double members_at = -1e6; // when they were read
    u32 count = 0;
    std::array<Walker, most_members> walkers;

    Fbox box{};    // round all of its figures
    Verdict sight;
    float distance = 0; // to the eye
    float saved = 0;    // time it has yet to go on for
    bool is_shown = false; // its walkers go about

    std::span<Walker> all() { return {walkers.data(), count}; }
    std::span<const Walker> all() const { return {walkers.data(), count}; }
    bool rests() const { return report.leg.rests() && along >= 0; }
};

class Squads
{
public:
    explicit Squads(const Ways& ways) : m_routes(ways) {}

    // What was read of a squad: it is followed from now on, or not any more.
    void take(const Report& report, const Source& source, u32& members_left);
    void forget(u16 id);
    void clear();

    // Time passes; the places of those who are in nobody's sight are numbers alone.
    void begin(float dt, const Player& player);
    void go_on(Squad& squad, float dt);
    // The figures of a squad that is in sight go where they are wanted.
    void walk(Squad& squad, float dt);
    // They are to be seen from now on: each at once where he is wanted. False where there is no ground to stand on.
    bool place(const Squad& squad, Walker& walker);
    // Or one of them where he has just stood as an object.
    bool place_at(Squad& squad, Walker& walker, const Fvector& stood, float yaw) const;

    std::span<Squad> all() { return m_squads; }
    std::span<const Squad> all() const { return m_squads; }
    Squad* find(u16 id);
    double now() const { return m_now; }

private:
    struct Wanted
    {
        Fvector from; // on the ground, close by
        u32 from_node;
        Fvector place;
        float yaw;
        float pace;    // of the place itself
        float hurry;   // the fastest he may go there
        bool is_still; // he looks where the member does
    };

    Routes m_routes;
    std::vector<Squad> m_squads;
    Player m_player;
    double m_now = 0;

    void take_leg(Squad& squad, const Leg& was);
    void read_members(Squad& squad, const Source& source) const;
    // The way it is on is known.
    static bool has_way(const Squad& squad);
    // Metres of that way for one of the simulation's.
    static float stretch(const Squad& squad);
    // Where on the ground a squad is at so many metres of its leg.
    Route::Spot spot(const Squad& squad, float along) const;
    Wanted wanted(const Squad& squad, const Walker& walker) const;
    static void put(Walker& walker, const Fvector& place, u32 node, float yaw, float speed);
    void measure(Squad& squad) const;
};

// As much of those of the level is read in a frame (configs\engine\far_squads.ltx).
struct ReadingPace
{
    u32 squads, members;

    void Read(const Tuning::Section& in)
    {
        in(squads, "squads", 1);
        in(members, "members", 1);
    }
};
inline const Tuning::Table<ReadingPace> g_far_reading{"engine_far_squads_reading"};

// Reads some of the simulation every frame: a few of all there are, to find those of the level, and a few of those.
class Reading
{
public:
    static constexpr u32 most_looked_at = 16;

    // As a level comes up.
    void all(const Source& source, Squads& squads);
    void go_on(const Source& source, Squads& squads);
    void begin() { *this = {}; }

private:
    u16 m_after = no_one;
    u32 m_next = 0;

    void discover(const Source& source, Squads& squads, u32& members_left);
};
} // namespace crowd::far_life

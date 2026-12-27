// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The decision trace: what the creatures and the offline world decide, record by record and in the order it is
// decided, for a comparison of two runs (tools/qa/ai/Read-AiTrace.py). Off, a hook costs one predictable branch.
// Replay fixes what else makes two runs differ: the time step, the random sequences, the budgets of the wall clock.
namespace AiTrace
{
// Appended to, never renumbered: the tool reads the numbers. A record belongs to an object; the meaning of a, b and c
// is given here for each event.
enum class Event : u8
{
    State, // a mutant's state: the new one, the one before
    Enemy, // the chosen enemy and the one before, as object ids
    Danger, // the selected danger: its type, its object, its time
    Capture, // a controller of a mutant takes one: the taken one, the taker
    Release, // the same, given back
    SquadCommand, // a: the command, b: the enemy or the leader, c: the direction or the place, hashed
    Motion, // a: the motion, b: the part of the body, c: the place it was started from
    PathAsked, // a: the start vertex, b: the destination
    PathBuilt, // a: the destination, b: the vertices of the path, c: 1 for a failure; aux: 0 level, 1 detail path
    Action, // a planner's action: the new one, the one before, c: the size of the planner, which tells planners apart
    Switch, // aux: 1 online, 0 offline
    ALifeRelease, // the offline world lets an object go
    ALifeUpdate, // a scheduled object of the offline world is updated: its graph vertex, its level vertex
    Cost, // aux: what was updated (Work), a: nanoseconds. Not a decision: never compared
    // What a creature is seen doing. Not decisions either.
    Footfall, // a foot leaves the ground: aux: the foot, a: how far it slid while it stood, mm, b: how long it stood, ms
    Shot, // a bullet leaves: the angles in hundredths of a degree, a: from the barrel, b: from the body's heading; c: mm from the muzzle; aux: 1 a dying hand
    Blow, // a strike is judged: a: the motion, b: thousandths of it that are behind, c: mm from what strikes to the victim; aux: 1 it hits
    Shaken, // one who aims has been struck and has his weapon again: a: how far the barrel went from the point, hundredths of a degree, b: how long it was off it, ms
};

enum class Work : u8
{
    Schedule,
    Frame,
    Vision,
    ObjectHandler,
    Offline,
};

struct Record
{
    u32 frame; // since the start of the trace
    u32 time; // ms of the game since the start of the trace
    u16 object;
    Event event;
    u8 aux;
    u32 a, b, c;
};
static_assert(sizeof(Record) == 24);

constexpr u16 no_object = u16(-1);
constexpr u32 none = u32(-1);

namespace detail
{
enum : u8
{
    mode_trace = 1,
    mode_replay = 2,
    mode_armed = 4, // a trace was asked for and starts with the world
};
// Changes between frames only, when no job runs.
extern u8 g_mode;

void write(Event event, u16 object, u8 aux, u32 a, u32 b, u32 c);
void frame();
} // namespace detail

IC bool tracing() { return detail::g_mode & detail::mode_trace; }
IC bool replaying() { return detail::g_mode & detail::mode_replay; }

// From any thread that decides something.
IC void put(Event event, u16 object, u32 a = 0, u32 b = 0, u32 c = 0, u8 aux = 0)
{
    if (tracing())
        detail::write(event, object, aux, a, b, c);
}

// One update of one object: its cost while a trace runs; in a replay the random sequence of the object's own.
class Update
{
    u64 m_start{};
    u16 m_object;
    Work m_work;

    void begin();
    void end() const;

public:
    Update(u16 object, Work work) : m_object(object), m_work(work)
    {
        if (detail::g_mode)
            begin();
    }
    ~Update()
    {
        if (m_start)
            end();
    }
    Update(const Update&) = delete;
    Update& operator=(const Update&) = delete;
};

// A vector as one number, for a comparison.
u32 hash(const Fvector& value);

// The offline world is made: the sequences of a replay begin.
void on_world();
// Every frame of a level, before its objects are updated.
IC void on_frame()
{
    if (detail::g_mode)
        detail::frame();
}
// The level goes: a trace that still runs ends here.
void on_level_unload();

void register_console();
} // namespace AiTrace

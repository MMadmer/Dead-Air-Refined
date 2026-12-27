// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// All instances of one effect that play at the moment. The numbers of eight instances lie side by side, so their program
// runs once for the eight; the particles of an emitter of an instance lie in pages of their own.
#pragma once

#include "Columns.h"
#include "Placement.h"

#include "xrEffects/Card/Keeper.h"
#include "xrEffects/Effect/Effect.h"
#include "xrEffects/Program/World.h"
#include "xrEffects/Run/Runner.h"

#include "Common/Noncopyable.hpp"

#include <memory>
#include <new>
#include <vector>

namespace effects
{
struct FreeNumbers
{
    bool are_of_another = false;

    void operator()(float* numbers) const
    {
        if (!are_of_another)
            ::operator delete(numbers, std::align_val_t(64));
    }
};
using Numbers = std::unique_ptr<float[], FreeNumbers>;
Numbers make_numbers(size_t count);

// Particles side by side, a column for each number of one.
struct Page
{
    Numbers numbers;
    u32 lanes = 0; // in use
};

// All but the last are full. Most emitters have one, which costs no list.
class Pages
{
    Page m_first;
    std::vector<Page> m_others;
    u32 m_count = 0;

public:
    u32 size() const { return m_count; }
    Page& operator[](const u32 i) { return i ? m_others[i - 1] : m_first; }
    const Page& operator[](const u32 i) const { return i ? m_others[i - 1] : m_first; }
    Page& last() { return (*this)[m_count - 1]; }
    void add(u32 numbers);
    // One whose memory lies in somebody else's.
    void add(float* numbers);
    // The first one's memory is kept for the next particles.
    void drop_last();
    void clear();
};

struct Box
{
    Fvector least{flt_max, flt_max, flt_max};
    Fvector greatest{-flt_max, -flt_max, -flt_max};

    bool is_empty() const { return least.x > greatest.x; }
    void add(const Fvector& point)
    {
        least.min(point);
        greatest.max(point);
    }
    void add(const Box& other)
    {
        least.min(other.least);
        greatest.max(other.greatest);
    }
    bool touches(const Box& other) const
    {
        return least.x <= other.greatest.x && greatest.x >= other.least.x && least.z <= other.greatest.z && greatest.z >= other.least.z &&
            least.y <= other.greatest.y && greatest.y >= other.least.y;
    }
    // From the point of it that is nearest; none from within and of an empty one.
    float distance_to(const Fvector& point) const
    {
        return is_empty() ? 0.f : Fvector(point).max(least).min(greatest).distance_to(point);
    }
};

// Out of the space of an effect into the world.
void move_box(Box& box, const Placement& place);

// What is known of the pages of a crowd that goes on at several levels or whose particles meet those near them: who is in a
// page are near one another in the world.
struct Herd
{
    struct Look
    {
        Box box; // whom of it may be met until its next tick
        u32 lanes = 0;
        u8 level = 0;
        bool goes = true;    // with this tick
        bool called = false; // somebody in it has a signal to answer
    };

    std::vector<Look> looks;
    float spread = 0, spread_sorted = 0; // how large the pages are together, now and after they were sorted
    float reach = 0; // how far around its place one of them is seen
    u32 fresh = 0;   // how many have been born since

    // Those who are near one another come into one page.
    static void sort(struct Crowd& crowd, const Layout& particle, const std::array<Kept, 3>& place, u32 lanes, u32 numbers);
};

// Where the cells of a grid lie and where each of their numbers is read: a pass that changes what it reads of the others
// reads it as it was.
struct CellsKept
{
    Numbers ground; // all pages, one behind the other
    std::vector<u32> columns;
    bool has_ticked = false;
};

// The particles of one emitter of one instance.
struct Crowd
{
    Pages pages;
    u32 living = 0;
    u32 next = 0; // the number of the next one born
    Box bounds;   // in the world, of those that live
    std::unique_ptr<Teller> told; // what they have told in this tick
    std::unique_ptr<card::Crowd> card; // when they live on the video card
    std::unique_ptr<Herd> herd;        // when they have levels
    std::unique_ptr<CellsKept> cells;  // of a grid that has begun
};

enum class Reaction : u8
{
    Stop,   // nothing more is born
    Remove, // it is gone at once
    Rest,   // it stands still until it may go on
};

// What keeps an effect from costing more than it gives.
struct Limits
{
    float distance = 0; // from the camera, where it ends; none when it is 0
    float fade = 0;     // where it begins to give birth to fewer
    float tick = 0;     // seconds, when it goes on in even steps; else with every frame
    float unseen = 0;   // seconds out of sight that are borne
    float margin = 0;   // around its bounds
    float weight = 1;   // how much of the budget's pressure it feels
    u32 most = 0;       // instances at once
    Reaction culled = Reaction::Stop;
    Reaction hidden = Reaction::Rest;
    bool sleeps_unseen = false;
    bool lod = true;    // goes on with fewer frames when it is small or out of sight
    bool oldest_yields = false; // makes room for a new one, and not the farthest
    float lasts = 0;    // seconds the grids go on when there are no particles any more
    float warm = 0, warm_tick = 0; // seconds it has lived through before it is seen, and the step they go by
};

struct Instance
{
    Placement place;
    Fvector before{};    // where it was in the last tick
    Fvector velocity{};
    Box bounds;          // in the world
    u32 handle = 0;
    u32 ticket = 0;      // of the particle that carries it
    u32 carrier = no_slot, carrier_generation = 0; // the effect that particle is of
    u32 seed = 0;
    u32 ticks = 0;
    u32 living = 0;
    float waiting = 0;   // seconds it has not lived through yet
    float since = 0;     // seconds from the time it was at `before`
    float speed = 1;
    float unseen = 0;    // seconds out of sight
    float distance = 0;  // from the camera
    float empty = 0;     // seconds without a particle, of one that has grids as well
    float spawn_scale = 1;
    float between = 1;   // of the last two ticks, for what is drawn
    u8 skipped = 0;      // frames since its last tick
    bool fresh = true;   // its first tick is still to come
    bool follows = false; // its velocity is what its places tell
    bool stopping = false;
    bool paused = false;
    bool asleep = false;
    bool hidden = false;
    bool in_hand = false; // it is drawn with what the player holds
    bool awaits = false;  // something it told is answered in its next tick only

    // The way it is taken while it stands still is no speed of it.
    void rest()
    {
        before = place.position;
        since = 0;
    }
    bool repeats = false; // it begins anew when it is over
    bool carries = false; // its particles have played what they carry
    bool is_visible = true;
    std::shared_ptr<const Body> body; // what it is on
    std::vector<std::pair<u32, EventRows>> told; // to it alone, by the numbers of the channels

    Holder holder() const { return {body.get(), place.position, velocity}; }
};

GridBox box_of(const Emitter& emitter, const Instance& it);
// Which cells of a grid something of the level goes through: two words for each page, a bit for each lane.
void find_solid(const World& world, const Emitter& emitter, const Instance& it, std::span<u32> bits);

// A program with what runs it.
struct Act
{
    std::shared_ptr<const Runner> runner;
    const float* constants = nullptr;

    Act() = default;
    Act(const Program& program, u32 lanes);
    explicit operator bool() const { return runner != nullptr; }
};

// Where the numbers of a birth go, behind those of the particle.
struct Births
{
    u32 fraction = no_slot, dt = no_slot, id = no_slot, index = no_slot, count = no_slot, group = no_slot, in_level = no_slot;
    u32 slots = 0; // with the particle's own

    Births() = default;
    Births(const Layout& particle, const Layout& born);
};

struct Troupe : private Noncopyable
{
    struct Part // an emitter
    {
        struct Heard
        {
            Act spawn;
            Births births;
            u32 event = no_slot;   // of the emitter it listens to
            u32 channel = no_slot; // of the world's
            bool is_late = false;  // it listens to one that comes after it
        };

        const Emitter* emitter;
        u32 lanes;   // of a page
        u32 numbers; // of a page
        float reach = -1; // how far from the effect any of them may be; measured when it is not given
        Act spawn, update;
        Births births;
        std::vector<Act> stages;
        std::vector<bool> stages_change_others; // a stage writes what it reads of the others
        std::vector<Heard> heard;
        u32 first_handler = 0; // among those of all emitters
        struct Showing
        {
            Act act; // none on the video card
            bool by_depth; // the farthest is drawn first
            float near_end, far_end; // from the camera, within which it is drawn
            bool unseen;             // out of sight too
            bool casts;              // so long as its shadow is in sight
        };
        std::vector<Showing> shows;
        bool active = true; // at this quality
        bool draws_unseen = false;
        bool is_herd = false;
        std::vector<u32> channels; // of each of its events, none for the effect's own
        bool tells;
    };

    struct Fold // eight instances
    {
        Numbers numbers;
        u8 living = 0;
    };

    // A number the engine tells: which of the tick's or of the instance's.
    struct Telling
    {
        u32 slot;
        u32 from;
        u32 width;
        u32 emitter;
        enum class Of : u8 { Tick, Instance, Count, SpawnScale, Exposure } of;
    };

    std::shared_ptr<const Effect> effect;
    Act start, update;
    std::vector<Part> parts;
    std::vector<Telling> tellings;
    std::vector<u32> order; // of the emitters: who tells events, then who hears them, otherwise as they are written
    u32 handlers = 0;
    Limits limits;
    u32 kind = no_slot;
    bool casts = false; // some of it shades the world

    std::vector<Fold> folds;
    std::vector<Instance> instances; // eight for a fold
    std::vector<Crowd> crowds;       // those of an instance side by side
    u32 playing = 0;
    std::vector<std::shared_ptr<const Effect>> children; // that its particles play

    // Milliseconds of all processors together, in this frame and smoothed over many.
    float cost = 0, usual_cost = 0;

    Troupe(std::shared_ptr<const Effect> effect, u32 quality);
    void set_quality(u32 quality);
    void find_order();

    u32 enter(); // a free place, its numbers at rest
    void leave(u32 instance);
    Crowd& crowd(const u32 instance, const u32 part) { return crowds[instance * parts.size() + part]; }
    // Of an instance: its first number, the others are `instance_lanes` apart.
    float* numbers(const u32 instance) { return folds[instance / instance_lanes].numbers.get() + instance % instance_lanes; }
    float number(const u32 instance, const Kept& kept) const
    {
        return kept.slot == no_slot ? std::bit_cast<float>(kept.bits)
                                    : folds[instance / instance_lanes].numbers[kept.slot * instance_lanes + instance % instance_lanes];
    }
    u32 whole(const u32 instance, const Kept& kept) const { return std::bit_cast<u32>(number(instance, kept)); }
    // The effect has come to its end: nothing more will be born.
    bool is_over(u32 instance) const;
    // Nobody lives in it any more. Cells do not count: they last for a time and go with it.
    bool is_empty(u32 instance) const;
    // For those who ask of cells: a grid under the number of each emitter, or nothing for an effect without any.
    std::vector<Cells> grids(u32 instance) const;
};

// What a tick is the same in for all instances, under the names the effects know it by.
struct TickNumbers
{
    float time;
    Fvector camera_position, camera_forward, camera_up, camera_right;
    Fvector wind, open_wind, gusts;
    u32 quality;
};
// And what of an instance.
struct InstanceNumbers
{
    float dt;
    u32 tick;
    Fvector position, previous_position, velocity;
    Fvector4 rotation;
    Fvector scale;
    float camera_distance;
    float unseen_time;
    u32 seed;
    float between;
    u32 stopping;
    Fvector middle;
    float radius;
};
} // namespace effects

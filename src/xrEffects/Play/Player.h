// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Plays effects: starts and ends them, moves them, lets time pass for all of them at once on the free processors, and
// decides which of them are worth it.
#pragma once

#include "Handle.h"
#include "Troupe.h"

#include "xrCore/Tuning.h"
#include "xrCore/_plane.h"

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>

namespace effects
{
struct Start
{
    Placement place;
    Fvector velocity{};
    u32 seed = 0;            // 0 for any
    bool must_play = false;  // whatever its limits say
    bool in_hand = false;    // it is drawn with what the player holds
    bool repeats = false;    // it begins anew when it is over, until it is stopped
    std::shared_ptr<const Body> body; // what it is on
};

// configs\engine\effects.ltx
struct SightRules
{
    float fades_over;   // the last share of the way, over which an effect disappears
    float shadow_reach; // metres behind a volume its shadow is looked for in sight

    void Read(const Tuning::Section& in)
    {
        in(fades_over, "fades_over", EPS);
        in(shadow_reach, "shadow_reach");
    }
};
inline const Tuning::Table<SightRules> g_effect_sight{"engine_effects_sight"};

// Whose eyes the effects are played for.
struct Viewer
{
    Fvector position{}, forward{0, 0, 1}, up{0, 1, 0}, right{1, 0, 0};
    std::array<Fplane, 6> sides{}; // what lies before all of them is in sight
    u32 sides_count = 0;
    float size_at_one = 1; // how much of the picture's height a metre takes from a metre away
    float farthest = 0;    // nothing is drawn beyond; 0 for no such limit
    Fvector shadows{};     // the way the sun's light goes, as long as the shadows that are looked for in sight; 0 for none

    bool sees(const Box& box) const;
    // Whether the shadow of what fills the box may be in sight, the box itself being there or not.
    bool sees_shadow(const Box& box) const;
    // How much is left of what stands so far away: 1 is whole. It goes over the last of its way.
    float share_at(float distance) const;

private:
    bool in_sight(const Box& box, const Fvector& way) const;
};

struct Moment
{
    float dt = 0;
    Viewer viewer;
    Fvector wind{}, open_wind{}, gusts{}; // as engine.wind and the others of these names
};

// A sound that a particle begins, takes along or ends. The game plays it.
struct Sounding
{
    Played::Deed deed;
    u32 ticket;            // what the particle knows it by; 0 for one it lets go at once
    std::string_view name; // of one that begins
    Fvector position;
    float volume, pitch;
    bool repeats;
    Handle whose;
};

// An event of the whole world with its record, as the game hears it.
// Who outside the effects listens to their channels.
enum class Ear : u8
{
    Game,
    Script,
    Count,
};

struct Heard
{
    std::string_view channel;
    const Layout* record;
    std::span<const float> numbers;
    Handle by; // the effect that told it, none for the game
    u32 emitter;
};

// One of the particles of an emitter that keeps their numbers: one with levels or signals.
struct Agent
{
    Handle effect;
    u32 emitter;
    u32 id;
};

struct PlayerCount
{
    u32 effects = 0, instances = 0, ticked = 0, asleep = 0, particles = 0, born = 0, refused = 0;
    float milliseconds = 0;
};

class Player : private Noncopyable
{
public:
    // An effect by its name; null when there is none or it is broken.
    using Find = std::function<std::shared_ptr<const Effect>(std::string_view name)>;

private:
    struct Slot
    {
        Troupe* troupe = nullptr;
        u32 instance = 0;
        u32 generation = 0;
    };
    struct Channel
    {
        std::string name;
        Layout record;
        EventRows now, next; // what is heard in this tick and what is told in it
        struct Origin
        {
            Handle by;
            u32 emitter;
            u32 rows;
        };
        std::vector<Origin> now_from, next_from;
    };
    struct Told
    {
        u32 channel;
        EventRows rows;
        Handle by;
        u32 emitter;
    };
    struct Spot // where an agent is kept
    {
        Troupe* troupe;
        const Troupe::Part* part;
        Crowd* crowd;
        u32 page, lane;
    };
    struct Family // effects of a kind
    {
        std::string name;
        u32 playing = 0;
        u32 most = 0;
    };
    struct Calling // an effect that a particle plays, takes along or ends
    {
        Troupe* by;
        Handle whose;
        Played::Deed deed;
        u32 which, ticket;
        Start start;
        float volume, pitch; // when it is a sound
        std::array<float, Played::most_given> given{};
    };
    // What comes of a fold's tick for the world. It waits until all are done.
    struct Outcome
    {
        std::vector<Calling> played;
        std::vector<std::pair<Troupe*, u32>> over;
        std::vector<Told> told;
        std::vector<card::Work> card; // for the video card, of each tick of the frame
        u32 ticked = 0, asleep = 0, particles = 0, born = 0;
    };
    struct Job
    {
        Troupe* troupe;
        u32 fold;
        u32 cost;
    };

    Find m_find;
    const World* m_world;
    std::vector<std::unique_ptr<Troupe>> m_troupes;
    std::map<const Effect*, u32> m_known;
    std::vector<Slot> m_slots;
    std::vector<u32> m_free;
    std::vector<Channel> m_channels;
    struct Carried // an effect or a sound that repeats
    {
        Handle whose, child;    // no child for a sound
        std::string_view sound; // of m_names
        Fvector position{};
        float volume = 1, pitch = 1;
    };
    std::unordered_map<u32, Carried> m_carried; // by the ticket a particle has for it
    // Another beginning every time: a ticket out of a save whose effect was over by then means nobody's.
    mutable std::atomic<u32> m_tickets{1u << 30 | (u32(std::chrono::steady_clock::now().time_since_epoch().count()) & 0x1fffffff)};
    std::set<std::string, std::less<>> m_names; // of sounds
    std::vector<Sounding> m_sounds;  // of this tick
    std::vector<Sounding> m_waiting; // of what was done since: for the next one
    std::vector<Family> m_kinds;
    std::vector<Job> m_jobs;
    Moment m_moment;
    TickNumbers m_numbers{};
    float m_time = 0;
    u32 m_quality = 3;
    u32 m_seed = 0x2545f491;
    float m_budget = 0;       // milliseconds of all processors in a frame, none when it is 0
    float m_pressure = 0;     // how far it is exceeded, from 0 to 1
    PlayerCount m_count;
    card::Keeper m_keeper;
    bool m_card_goes_on = true;
    std::array<std::function<void(const Heard&)>, size_t(Ear::Count)> m_ears;

    Troupe& troupe_of(const std::shared_ptr<const Effect>& effect);
    u32 channel_named(std::string_view name, const Layout& record);
    u32 last_channel(std::string_view name) const; // none has the name: no_slot
    const Slot* find(Handle handle) const;
    Instance* instance_of(Handle handle);
    std::optional<Spot> spot_of(const Agent& agent) const;
    void call(const Spot& spot, u32 signal, const Fvector& place, float power) const;
    bool makes_room(Troupe& troupe, const Start& start);
    void leave(Troupe& troupe, u32 instance);

    void tick_fold(Troupe& troupe, u32 fold, Outcome& outcome);
    bool weigh(const Troupe& troupe, Instance& it, u32 instance, Outcome& outcome) const;
    void tell(Troupe& troupe, u32 fold, u32 who, std::span<const float> dt) const;
    void run_instances(const Troupe& troupe, const Act& act, u32 fold, u32 who) const;
    void live(Troupe& troupe, u32 instance, float dt, u32 time, Outcome& outcome) const;
    void begin_cells(Troupe& troupe, u32 instance, u32 number) const;
    void live_on_card(Troupe& troupe, u32 instance, float dt, u32 time, card::Work& work) const;
    // What an effect hears of a channel: what all are told and what it is told alone. A long frame is lived through in several
    // ticks, the first of which hears it.
    template <typename Visit>
    void each_heard(const Instance& it, const u32 channel, const u32 time, Visit&& visit) const
    {
        if (time)
            return;
        visit(m_channels[channel].now);
        for (const auto& [number, rows] : it.told)
            if (number == channel)
                visit(rows);
    }
    void rank(const Troupe::Part& part, Crowd& crowd, const Instance& it) const;
    void look_over(const Troupe::Part& part, Crowd& crowd, const Instance& it, float dt) const;
    void gather(const Troupe::Part& part, Crowd& crowd, const Instance& it, u32 born) const;
    void link(Troupe& troupe, u32 instance, u32 number, u32 stage) const;
    void meet(Troupe& troupe, u32 instance, u32 part, u32 stage) const;
    void measure(Troupe& troupe, u32 instance) const;
    void measure_herd(const Troupe::Part& part, Crowd& crowd, Box& box) const;
    void settle(Outcome& outcome);
    std::string_view name_of_sound(std::string_view name) { return *m_names.emplace(name).first; }
    // What the particles of an effect carry has nobody any more.
    void let_go(Handle whose);
    std::vector<u8> keep(Handle handle, u32 depth) const;
    Handle restore(std::span<const u8> bytes, u32 depth);

    friend class Show;
    friend class Inspector;

public:
    Player(Find find, const World* world);
    ~Player();

    Handle play(std::string_view name, const Start& start);
    Handle play(const std::shared_ptr<const Effect>& effect, const Start& start);
    // Nothing more is born; what lives lives out.
    void stop(Handle handle);
    void remove(Handle handle);
    bool is_playing(Handle handle) const { return find(handle) != nullptr; }
    // What its particles have to be heard with since the last tick, in their order. Until the next one.
    std::span<const Sounding> sounds() const { return m_sounds; }
    bool is_stopping(Handle handle) const;

    // From the beginning once more; the particles there are stay.
    void restart(Handle handle);

    void place(Handle handle, const Placement& place);
    // Without a velocity it follows from the places.
    void place(Handle handle, const Placement& place, const Fvector& velocity);
    void pause(Handle handle, bool paused);
    void hide(Handle handle, bool hidden);
    void set_speed(Handle handle, float speed);
    // A number the effect calls user.<name>; false when it has none.
    bool set(Handle handle, std::string_view name, std::span<const float> value);
    Placement place_of(Handle handle) const;
    Box bounds_of(Handle handle) const;
    u32 particles_of(Handle handle) const;

    // To all effects that listen to the channel. False when none ever did.
    bool tell(std::string_view channel, std::span<const float> numbers);
    // What a record of the channel is made of; none until an effect that knows of it has played.
    const Layout* record_of(std::string_view channel) const;
    // To one alone.
    bool tell(Handle handle, std::string_view channel, std::span<const float> numbers);
    void listen(Ear ear, std::function<void(const Heard&)> listener) { m_ears[size_t(ear)] = std::move(listener); }

    // ---- Crowds: particles that stay and are known by their numbers. In Agents.cpp.
    // no_slot when there is none of this name.
    u32 emitter_of(Handle handle, std::string_view name) const;
    // Those within a radius of a place, all when it is 0, answer the signal in their next tick. How many there are.
    u32 call(Handle handle, u32 emitter, std::string_view signal, const Fvector& place, float radius, float power);
    bool call(const Agent& agent, std::string_view signal, const Fvector& place, float power);
    // The first of them within a radius of the way from one place to another, as a bullet flies: it answers the signal, whose
    // place is where the way begins. Its number, no_slot when nobody stands there.
    u32 call_along(Handle handle, u32 emitter, std::string_view signal, const Fvector& from, const Fvector& to, float radius, float power);
    std::vector<u32> agents_near(Handle handle, u32 emitter, const Fvector& place, float radius) const;
    // What is kept of one under a name such as "position"; none when it is gone or nothing of the name is kept.
    std::optional<std::array<float, 4>> get(const Agent& agent, std::string_view name) const;
    std::optional<Type> type_of(const Agent& agent, std::string_view name) const;
    bool set(const Agent& agent, std::string_view name, std::span<const float> value);
    bool remove(const Agent& agent);

    // An effect as it is now, for a save, and one made again from such bytes; none when they are broken or the effect is there
    // no more. What an effect of a changed file still knows by its name comes back, and so does what its particles carry. In
    // Keep.cpp.
    std::vector<u8> keep(const Handle handle) const { return keep(handle, 0); }
    Handle restore(const std::span<const u8> bytes) { return restore(bytes, 0); }

    void set_quality(u32 quality);
    void set_budget(const float milliseconds) { m_budget = milliseconds; }
    // An effect has been read anew: what plays of it starts from its beginning.
    void replace(const std::shared_ptr<const Effect>& before, const std::shared_ptr<const Effect>& now);

    void tick(const Moment& moment);
    const PlayerCount& count() const { return m_count; }
    float pressure() const { return m_pressure; }
    // The books of what lives on the video card, for who drives it.
    card::Keeper& keeper() { return m_keeper; }
};
} // namespace effects

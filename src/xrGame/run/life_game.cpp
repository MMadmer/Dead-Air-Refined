// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "run/life_game.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/game_sv_base.h"
#include "alife/life_evidence.h"
#include "alife/life_facts.h"
#include "alife/life_map.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/save_extension_chunk_ids.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"
#include "run/life_rules.h"
#include "script/life_script.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "xrCore/Prof.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"
#include "xrXms/xms_core.h"
#include "xrEngine/device.h"

#include "xrLife/Record.h"
#include "xrLife/World.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

namespace LifeGame
{
// What the writer's thread is given. Whichever of the chunks is asked for first, all three are written then.
struct Saved
{
    LifeView::World world;
    life::record::Pending pending;
    xr_vector<u8> asleep;
    mutable std::once_flag written;
    mutable life::record::Bytes bytes;
};

namespace
{
using LifeCarry::Carried;
using Moments = std::chrono::steady_clock;
using std::chrono::microseconds;
using std::chrono::milliseconds;

constexpr u16 no_object = 0xffff;
constexpr s64 day_long = 86'400'000; // milliseconds

struct Pace
{
    u32 share, share_of_intents, share_loading, share_after_leap; // microseconds
    u32 dark_for, between_jobs, between_jobs_idle, between_looks, patience; // milliseconds

    void Read(const Tuning::Section& in)
    {
        in(share, "share");
        in(share_of_intents, "share_of_intents");
        in(share_loading, "share_loading");
        in(share_after_leap, "share_after_leap");
        in(dark_for, "dark_for");
        in(between_jobs, "between_jobs");
        in(between_jobs_idle, "between_jobs_idle");
        in(between_looks, "between_looks");
        in(patience, "patience");
    }
};
const Tuning::Table<Pace> g_pace{"engine_life_pace"};

// ---- the job --------------------------------------------------------------------------------------------------------

enum class Kind : u8
{
    Compose,
    Resume,
    Step
};

// What a job is given and what comes of it. It holds all of it itself: whoever lets go of it leaves it to finish alone.
struct Work
{
    Kind kind = Kind::Step;
    std::shared_ptr<life::World> core;
    life::Beginning beginning;
    std::shared_ptr<life::State> saved;
    xr_vector<life::Fact> facts;
    xr_vector<life::Wish> wishes;
    life::Time until = 0;
    u32 releases = 0; // LifeFacts::Releases() when the facts were taken

    std::shared_ptr<const life::State> state;
    xr_vector<life::Intent> intents;
    life::Time next = life::never;
    double lasted = 0; // milliseconds
};

double milliseconds_since(const Moments::time_point begun)
{
    return std::chrono::duration<double, std::milli>(Moments::now() - begun).count();
}

void drop_outdated(xr_vector<life::Intent>& intents, const life::State& state);

void live(Work& work)
{
    Prof::Zone zone("life.step");
    const Moments::time_point begun = Moments::now();
    LifeMap::Workers team;
    switch (work.kind)
    {
    case Kind::Compose: work.core->compose(work.beginning, work.facts, team); break;
    case Kind::Resume:
        work.core->resume(std::move(*work.saved), work.facts, team);
        work.saved.reset();
        break;
    case Kind::Step:
        work.core->prefer(work.wishes);
        work.core->step(work.facts, work.until, team);
        break;
    }
    work.core->take(work.intents);
    work.state = work.core->publish();
    drop_outdated(work.intents, *work.state);
    work.next = work.core->next();
    work.lasted = milliseconds_since(begun);
}

// ---- the session ----------------------------------------------------------------------------------------------------

struct Waiting // an intent that is not carried out yet
{
    life::Intent intent;
    u32 releases = 0;      // of the job it comes from
    u32 put_off_since = 0; // Device.dwTimeGlobal; 0 it was not
    bool is_near = false;  // it is about somebody on the player's level
    bool is_over = false;
};

struct Session
{
    bool settled = false; // LifeDecisions::Settle was called
    bool begun = false;
    std::shared_ptr<life::World> core;
    std::shared_ptr<Work> work; // of the job that runs
    TaskHandle job;

    xr_vector<Waiting> queue;
    size_t at = 0;            // where the round through the queue stands
    xr_vector<u16> put_off;   // squads whose last plan was put off in this round: a later one waits behind it

    xr_string modes; // of the game when the rows were read
    xr_vector<life::Fact> pending; // out of the save: for the first step
    xr_vector<u8> asleep;
    life::Time next_event = life::never;
    bool leapt = false;
    Moments::time_point next_job, next_look, dark_until;
    life::fact::PlayerAt player;
};
Session s_session;

// The chunks of the save that is being loaded; nothing in a new game, empty ones when the save has none.
std::optional<life::record::Bytes> s_loaded;

struct Meter
{
    double facts = 0, apply = 0, scripts = 0;
    u32 frames = 0;
};
Meter s_meter;
Costs s_costs;

struct Recorder
{
    xr_string file;
    xr_vector<life::Fact> facts;
};
Recorder s_recorder;

Moments::time_point s_deadline;
bool is_spent() { return Moments::now() >= s_deadline; }

class Timed
{
    double& m_sum;
    Moments::time_point m_begun = Moments::now();

public:
    explicit Timed(double& sum) : m_sum(sum) {}
    ~Timed() { m_sum += milliseconds_since(m_begun); }
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;
};

void count_frame()
{
    constexpr u32 counted = 1000;
    if (++s_meter.frames < counted)
        return;
    s_costs.facts = s_meter.facts / counted;
    s_costs.apply = s_meter.apply / counted;
    s_costs.scripts = s_meter.scripts / counted;
    s_meter = {};
}

CSE_ALifeDynamicObject* object_now(const u16 id) { return ai().alife().objects().object(id, true); }

void begin_job(std::shared_ptr<Work> work)
{
    s_session.work = work;
    s_session.next_job = Moments::now() + milliseconds{g_pace->between_jobs};
    ++s_costs.jobs;
    s_session.job = TaskScheduler->AddJob(JobPriority::Normal, "life", [work = std::move(work)] { live(*work); });
}

// ---- the player -----------------------------------------------------------------------------------------------------

// He has communities of his own, named after those he may join.
u8 community_of_player(const life::Rules& rules)
{
    constexpr std::string_view of_his_own = "actor_";
    const int own = g_actor->Community();
    if (own < 0 || size_t(own) >= rules.communities.size())
        return life::none8;
    const xr_string& name = rules.communities[size_t(own)].name;
    const u8 joined =
        name.starts_with(of_his_own) ? rules.community_named(name.c_str() + of_his_own.size()) : life::none8;
    return joined == life::none8 ? u8(own) : joined;
}

life::fact::PlayerAt player_now(const LifeView::World& world)
{
    life::fact::PlayerAt at;
    const u32 vertex = g_actor->ai_location().game_vertex_id();
    if (vertex < world.map->vertices.size())
    {
        at.vertex = life::Index(vertex);
        at.level = world.map->vertices[vertex].level;
        at.place = LifeMap::PlaceAt(*world.map, at.vertex, g_actor->Position());
    }
    at.community = community_of_player(*world.rules);
    at.step = world.rules->step_of(u32(std::max(g_actor->Rank(), 0)));
    at.asleep = g_actor->HasInfo("actor_is_sleeping");
    return at;
}

bool is_same(const life::fact::PlayerAt& a, const life::fact::PlayerAt& b)
{
    return std::tie(a.vertex, a.place, a.level, a.community, a.step, a.asleep) ==
        std::tie(b.vertex, b.place, b.level, b.community, b.step, b.asleep);
}

// The squads that go with him are a table of the base game's scripts, by the number of the squad.
xr_vector<u16> companions_now()
{
    xr_vector<u16> squads;
    lua_State* const L = GEnv.ScriptEngine->lua();
    if (!L)
        return squads;
    const int top = lua_gettop(L);
    lua_getglobal(L, "axr_companions");
    if (lua_istable(L, -1))
    {
        lua_getfield(L, -1, "companion_squads");
        if (lua_istable(L, -1))
            for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
                if (lua_type(L, -2) == LUA_TNUMBER && lua_toboolean(L, -1))
                    squads.push_back(u16(lua_tointeger(L, -2)));
    }
    lua_settop(L, top);
    return squads;
}

void tell_who_goes_along()
{
    using LifeDecisions::Decision;
    using LifeDecisions::HeldByScript;
    const bool goals_are_foreign =
        HeldByScript(Decision::SquadGoal) || HeldByScript(Decision::MayGo) || HeldByScript(Decision::HowGood);
    LifeFacts::Led(goals_are_foreign, companions_now());
}

void look_at_player(const LifeView::World& world)
{
    const Moments::time_point now = Moments::now();
    if (now < s_session.next_look || !g_actor)
        return;
    s_session.next_look = now + milliseconds{g_pace->between_looks};
    tell_who_goes_along();
    const life::fact::PlayerAt player = player_now(world);
    if (is_same(player, s_session.player))
        return;
    s_session.player = player;
    LifeFacts::Tell(player);
}

// ---- intents --------------------------------------------------------------------------------------------------------

template <typename... Alternatives>
bool is_one_of(const life::intent::Any& what)
{
    return (std::holds_alternative<Alternatives>(what) || ...);
}

// Of a squad's plan: it takes the place of the one before.
bool is_plan(const life::intent::Any& what)
{
    using namespace life::intent;
    return is_one_of<Go, Stand, Arrive, Ask, Leave, Merge>(what);
}

// The core has parted with whom it is about, or has counted him out already.
bool is_last_word(const life::intent::Any& what)
{
    using namespace life::intent;
    return is_one_of<Leave, Merge, Die, Thin>(what);
}

// What is promised to somebody waits for him as long as it takes.
bool is_promise(const life::intent::Any& what)
{
    const auto* const rise = std::get_if<life::intent::Rise>(&what);
    return rise && rise->kit;
}

bool is_near(const LifeView::World& world, const life::Intent& intent)
{
    const life::Index here = world.state->player.level;
    if (here == life::none)
        return false;
    const life::Map& map = *world.map;
    if (intent.object != no_object)
    {
        const CSE_ALifeDynamicObject* const object = object_now(intent.object);
        return object && object->m_tGraphID < map.vertices.size() && map.vertices[object->m_tGraphID].level == here;
    }
    if (const auto* const born = std::get_if<life::intent::Bear>(&intent.what))
    {
        const life::Index from = born->from < map.places.size() ? born->from : born->place;
        return from < map.places.size() && map.places[from].level == here;
    }
    // Words, acts and the clock are for him.
    return !is_one_of<life::intent::AskLines, life::intent::Own, life::intent::Supply>(intent.what);
}

void begin_round()
{
    std::erase_if(s_session.queue, [](const Waiting& waiting) { return waiting.is_over; });
    s_session.at = 0;
    s_session.put_off.clear();
}

void take_in(xr_vector<life::Intent>& intents, const u32 releases, const LifeView::World& world)
{
    if (intents.empty())
        return;
    begin_round();
    xr_vector<Waiting>& queue = s_session.queue;
    queue.reserve(queue.size() + intents.size());
    for (life::Intent& intent : intents)
        queue.push_back({ .intent = std::move(intent), .releases = releases });
    intents.clear();
    for (Waiting& waiting : queue)
        waiting.is_near = is_near(world, waiting.intent);
    const auto goes_first = [](const Waiting& a, const Waiting& b) {
        return a.is_near != b.is_near ? a.is_near : a.intent.number < b.intent.number;
    };
    if (!std::ranges::is_sorted(queue, goes_first))
        std::ranges::stable_sort(queue, goes_first);
}

enum class Verdict : u8
{
    Holds,
    Outdated, // the core knows better already, or a script leads: nothing goes back
    Void
};

// The plan of a generation that is past still holds when the present one says the same.
bool is_plan_of(const life::Company& company, const life::Intent& intent)
{
    if (company.generation == intent.generation)
        return true;
    if (const auto* const go = std::get_if<life::intent::Go>(&intent.what))
        return company.way == life::Way::Walks && company.goal == go->goal;
    if (const auto* const stand = std::get_if<life::intent::Stand>(&intent.what))
        return company.way != life::Way::Stays && company.vertex == stand->vertex;
    if (const auto* const arrive = std::get_if<life::intent::Arrive>(&intent.what))
        return company.way == life::Way::Stays && company.place == arrive->place;
    if (std::holds_alternative<life::intent::Ask>(intent.what))
        return company.way == life::Way::Stays;
    return true;
}

// What was said over the air is heard whatever became of the one who said it.
bool is_about_the_object(const life::Intent& intent)
{
    return intent.object != no_object && !std::holds_alternative<life::intent::Say>(intent.what);
}

// By the state alone: what the object is does not matter here.
bool is_outdated(const life::Intent& intent, const life::State& state)
{
    if (!is_about_the_object(intent))
        return false;
    if (intent.serial > life::the_player)
    {
        const life::Index i = state.person(intent.serial);
        if (i == life::none)
            return !is_last_word(intent.what);
        const life::Person& person = state.people[i];
        const auto* const task = std::get_if<life::intent::Do>(&intent.what);
        return task && person.object == intent.object && person.generation != intent.generation &&
            (person.seat != task->seat || person.activity != task->activity);
    }
    if (!intent.key)
        return false;
    const life::Index i = state.company_keyed(intent.key);
    if (i == life::none)
        return !is_last_word(intent.what);
    return state.companies[i].object == intent.object && !is_plan_of(state.companies[i], intent);
}

// A leap of days brings all the plans of these days, and of each squad only the last ones hold.
void drop_outdated(xr_vector<life::Intent>& intents, const life::State& state)
{
    std::erase_if(intents, [&state](const life::Intent& intent) { return is_outdated(intent, state); });
}

Verdict judge(const Waiting& waiting, const LifeView::World& world, CSE_ALifeDynamicObject*& object)
{
    const life::Intent& intent = waiting.intent;
    const life::State& state = *world.state;
    object = nullptr;
    if (!is_about_the_object(intent))
        return Verdict::Holds;
    if (LifeFacts::GoneSince(intent.object, waiting.releases))
        return Verdict::Void;
    object = object_now(intent.object);
    if (!object)
        return Verdict::Void;

    const bool last_word = is_last_word(intent.what);
    const u32 section = crc32(object->s_name.c_str(), u32(object->s_name.size()));
    if (intent.serial > life::the_player)
    {
        const life::Index i = state.person(intent.serial);
        if (i == life::none)
            return last_word ? Verdict::Holds : Verdict::Outdated;
        const life::Person& person = state.people[i];
        if (person.object != intent.object || state.pasts[i].section_crc != section)
            return Verdict::Void;
        return is_outdated(intent, state) ? Verdict::Outdated : Verdict::Holds;
    }
    if (!intent.key)
        return Verdict::Holds;

    // Whoever a script has given an order to meanwhile is its own: LifeTurns::Squads tells the core.
    if (is_plan(intent.what))
        if (const auto* const squad = smart_cast<const CSE_ALifeOnlineOfflineGroup*>(object);
            squad && squad->brain().led_by_script())
            return Verdict::Outdated;
    const life::Index i = state.company_keyed(intent.key);
    if (i == life::none)
        return last_word ? Verdict::Holds : Verdict::Outdated;
    const life::Company& company = state.companies[i];
    if (company.object != intent.object || company.crc != u16(section ^ (section >> 16)))
        return Verdict::Void;
    return is_outdated(intent, state) ? Verdict::Outdated : Verdict::Holds;
}

// What a purse or a rank was to change by and did not.
void take_back(const life::Intent& intent)
{
    if (const auto* const purse = std::get_if<life::intent::Purse>(&intent.what); purse && !purse->outright)
        LifeFacts::Tell(life::fact::Gained{ .object = intent.object, .money = -purse->money });
    if (const auto* const rise = std::get_if<life::intent::Rise>(&intent.what); rise && !rise->outright && !rise->kit)
        LifeFacts::Tell(life::fact::Gained{ .object = intent.object, .rank = -rise->rank });
}

// He is still there although the core has let him go, so it meets him again.
void tell_anew(const Waiting& waiting)
{
    if (LifeFacts::GoneSince(waiting.intent.object, waiting.releases))
        return;
    CSE_ALifeDynamicObject* const object =
        waiting.intent.object == no_object ? nullptr : object_now(waiting.intent.object);
    if (!object)
        return;
    if (const auto* const member = smart_cast<const CSE_ALifeMonsterAbstract*>(object))
        if (CSE_ALifeDynamicObject* const his = object_now(member->m_group_id))
            LifeFacts::Registered(*his);
    LifeFacts::Registered(*object);
    if (const auto* const squad = smart_cast<const CSE_ALifeOnlineOfflineGroup*>(object))
        for (const auto& [id, member] : squad->squad_members())
            if (CSE_Abstract::is_live_object(member))
                LifeFacts::Registered(*member);
}

// Whether there is nothing more to do about it.
bool carry(Waiting& waiting, const LifeView::World& world)
{
    const life::Intent& intent = waiting.intent;
    const bool plan = is_plan(intent.what) && intent.key;
    if (plan && std::ranges::contains(s_session.put_off, intent.object))
        return false;

    CSE_ALifeDynamicObject* object = nullptr;
    const Verdict verdict = judge(waiting, world, object);
    Carried carried = Carried::Void;
    if (verdict == Verdict::Holds)
    {
        const LifeCarry::Order order{ intent, object, world };
        carried = std::visit([&order](const auto& what) { return LifeCarry::Carry(order, what); }, intent.what);
    }
    if (carried == Carried::Done)
        return true;
    if (carried == Carried::Later)
    {
        const u32 now = std::max(Device.dwTimeGlobal, 1u);
        if (!waiting.put_off_since)
            waiting.put_off_since = now;
        if (now - waiting.put_off_since < g_pace->patience || is_promise(intent.what))
        {
            if (plan)
                s_session.put_off.push_back(intent.object);
            return false;
        }
    }
    if (verdict == Verdict::Holds)
        take_back(intent);
    if (verdict != Verdict::Outdated)
        LifeFacts::Tell(life::fact::Void{ intent.number, intent.serial, intent.key });
    if (is_last_word(intent.what))
        tell_anew(waiting);
    return true;
}

// At least one a frame, whatever the share is.
void carry_out(const LifeView::World& world)
{
    Prof::Zone zone("life.apply");
    const Timed timed(s_meter.apply);
    if (s_session.at >= s_session.queue.size())
        begin_round();
    while (s_session.at < s_session.queue.size())
    {
        Waiting& waiting = s_session.queue[s_session.at++];
        if (waiting.is_over)
            continue;
        waiting.is_over = carry(waiting, world);
        if (is_spent())
            break;
    }
}

void take_turns(const LifeView::World& world)
{
    Prof::Zone zone("life.scripts");
    const Timed timed(s_meter.scripts);
    LifeTurns::Squads(world, &is_spent);
    LifeTurns::Births(world, &is_spent);
    LifeTurns::Day(world, &is_spent);
    LifeTurns::Bodies(world, &is_spent);
    LifeTurns::Acts(world, &is_spent);
    LifeTurns::Zone(world, &is_spent);
    LifeTurns::Goods(world, &is_spent);
    LifeTurns::Word(world, &is_spent);
    LifeTurns::Air(world, &is_spent);
    LifeDecisions::Watch();
}

// ---- the beginning --------------------------------------------------------------------------------------------------

u64 mixed(u64 value)
{
    value += 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

// Whose death was not entered yet when the game was saved is no more among those who are there. He is counted in as he
// was, so that the first step enters his death and not a man who was never heard of again.
void count_in_the_fallen(const life::State& state, xr_vector<life::Fact>& census)
{
    for (const life::Fact& fact : s_session.pending)
    {
        const auto* const died = std::get_if<life::fact::Died>(&fact.what);
        if (!died || died->object == no_object)
            continue;
        const auto person = std::ranges::find_if(state.people,
            [died](const life::Person& one) { return one.alive() && one.object == died->object; });
        if (person == state.people.end())
            continue;
        const auto is_he = [died](const life::Fact& other) {
            const auto* const here = std::get_if<life::fact::PersonHere>(&other.what);
            return here && here->object == died->object;
        };
        if (std::ranges::any_of(census, is_he))
            continue;
        const life::Past& past = state.pasts[size_t(person - state.people.begin())];
        life::fact::PersonHere here;
        here.object = person->object;
        here.squad = person->company < state.companies.size() ? state.companies[person->company].object : no_object;
        here.section = past.section_crc;
        here.community = person->community;
        here.rank = person->rank;
        here.health = person->health;
        here.evidence = past.evidence;
        here.purse = person->purse;
        here.succession = state.name(past.successor);
        census.push_back({ 0, std::move(here) });
    }
}

life::fact::PersonHere* person_in(life::Fact& fact) { return std::get_if<life::fact::PersonHere>(&fact.what); }
life::fact::SquadHere* squad_in(life::Fact& fact) { return std::get_if<life::fact::SquadHere>(&fact.what); }

// Who has a new body since the state was taken is known by it in the census.
void give_new_bodies(life::State& state)
{
    for (const life::Fact& fact : s_session.pending)
    {
        const auto* const done = std::get_if<life::fact::Done>(&fact.what);
        if (!done || done->object == no_object)
            continue;
        const auto person = std::ranges::find(state.people, done->serial, &life::Person::serial);
        if (person == state.people.end() || !person->alive())
            continue;
        person->object = done->object;
        if (done->section)
            state.pasts[size_t(person - state.people.begin())].section_crc = done->section;
    }
}

// Whose birth was not entered yet stands in the census like everybody else: it takes what only the birth knew.
void name_the_newborn(xr_vector<life::Fact>& census)
{
    for (life::Fact& fact : s_session.pending)
    {
        if (const auto* const born = squad_in(fact); born && born->answers)
        {
            for (life::Fact& other : census)
                if (auto* const here = squad_in(other); here && here->object == born->object)
                    here->answers = born->answers;
        }
        else if (const auto* const child = person_in(fact); child && child->evidence & life::fact::Evidence::Newborn)
        {
            for (life::Fact& other : census)
                if (auto* const here = person_in(other); here && here->object == child->object)
                    here->evidence = u16(here->evidence | life::fact::Evidence::Newborn);
        }
    }
}

// Whom the life has let go, but the game has not yet, is still in the census. The life is not to meet him as a stranger.
void leave_out_the_dismissed(xr_vector<life::Fact>& census)
{
    xr_vector<u16> bereft; // squads that somebody is taken from
    for (const Waiting& waiting : s_session.queue)
    {
        const life::Intent& intent = waiting.intent;
        const u16 object = intent.object;
        if (object == no_object || !is_last_word(intent.what))
            continue;
        const auto* const thin = std::get_if<life::intent::Thin>(&intent.what);
        const auto* const merge = std::get_if<life::intent::Merge>(&intent.what);
        for (life::Fact& fact : census)
        {
            if (auto* const squad = squad_in(fact); squad && squad->object == object)
            {
                if (thin)
                    squad->count = std::min(squad->count, thin->count);
                if (!thin || !squad->count)
                    squad->object = no_object;
            }
            else if (auto* const person = person_in(fact))
            {
                if (person->object == object)
                {
                    bereft.push_back(person->squad);
                    person->object = no_object;
                }
                else if (person->squad == object && merge)
                    person->squad = merge->into;
                else if (person->squad == object && !thin)
                    person->object = no_object;
            }
        }
    }
    for (const u16 id : bereft)
    {
        const bool has_somebody = std::ranges::any_of(census, [id](life::Fact& fact) {
            const auto* const person = person_in(fact);
            return person && person->object != no_object && person->squad == id;
        });
        for (life::Fact& fact : census)
            if (auto* const squad = squad_in(fact); squad && squad->object == id && !has_somebody)
                squad->object = no_object;
    }
    std::erase_if(census, [](life::Fact& fact) {
        const auto* const person = person_in(fact);
        const auto* const squad = squad_in(fact);
        return (person && person->object == no_object) || (squad && squad->object == no_object);
    });
}

// The census has the purses and the ranks of the game: what others changed is in them, and what the life has decided and
// the game is still to carry out is not.
void count_in_what_is_decided(xr_vector<life::Fact>& census)
{
    std::erase_if(s_session.pending,
        [](const life::Fact& fact) { return std::holds_alternative<life::fact::Gained>(fact.what); });

    xr_vector<life::fact::PersonHere*> people(0x10000);
    for (life::Fact& fact : census)
        if (auto* const person = person_in(fact))
            people[person->object] = person;
    for (const Waiting& waiting : s_session.queue)
    {
        life::fact::PersonHere* const person = people[waiting.intent.object];
        if (!person)
            continue;
        if (const auto* const purse = std::get_if<life::intent::Purse>(&waiting.intent.what); purse && !purse->outright)
            person->purse = u32(std::clamp<s64>(s64(person->purse) + purse->money, 0, life::most_money));
        if (const auto* const rise = std::get_if<life::intent::Rise>(&waiting.intent.what);
            rise && !rise->outright && !rise->kit)
            person->rank = u16(std::clamp(person->rank + rise->rank, 0, 0xffff));
    }
}

// Behind the loading screen: the settings, the ground and everybody who is there are read at once, the life itself is
// made by a job.
bool begin()
{
    const CALifeSimulator& alife = ai().alife();
    const CSE_ALifeCreatureActor* const actor = alife.graph().actor();
    if (!g_actor || !actor)
        return false;

    const Moments::time_point begun = Moments::now();
    LifeEvidence::Learn({
        .family = &LifeRules::FamilyOf,
        .community = &LifeRules::CommunityOf,
        .squad_kind = &LifeRules::SquadKindOf,
        .calling = &LifeRules::CallingOf,
        .source = &LifeRules::SourceAt,
        .region = &LifeRules::RegionOf,
        .neutral = &LifeRules::IsNeutral,
        .never_falls = &LifeRules::NeverFalls,
        .radio = &LifeRules::IsRadio,
    });
    LifeView::World world;
    world.rules = LifeRules::Read();
    world.map = LifeMap::Build(*world.rules);
    LifeView::Show(world); // the ground is known before anybody lives on it
    LifeFacts::Open(&LifeBodies::WhoSaw);
    s_session.begun = true;
    s_session.modes = XMS::ActiveModesCsv();
    s_session.core = std::make_shared<life::World>(world.rules, world.map);

    const auto work = std::make_shared<Work>();
    work->kind = Kind::Compose;
    work->core = s_session.core;

    if (s_loaded && !(s_loaded->zone.empty() && s_loaded->world.empty()))
    {
        auto saved = std::make_shared<life::State>();
        life::record::Pending pending;
        xr_string why;
        if (life::record::read(*s_loaded, *world.rules, *world.map, *saved, pending, s_session.asleep, why))
        {
            // When the game began is in the save here alone.
            Level().Server->GetGameState()->alife().time_manager().set_start_game_time(u64(saved->clock.start));
            s_session.pending = std::move(pending.facts);
            give_new_bodies(*saved);
            work->kind = Kind::Resume;
            work->saved = saved;
            world.state = std::move(saved);
            for (life::Intent& intent : pending.intents)
                s_session.queue.push_back({ .intent = std::move(intent) });
        }
        else
        {
            Msg("! [LIFE] The life in the save cannot be read (%s): it is made anew out of who is there", why.c_str());
            s_session.asleep.clear();
        }
    }

    const u64 started = alife.time_manager().start_game_time(), now = alife.time_manager().game_time();
    life::Beginning& beginning = work->beginning;
    beginning.start = s64(started);
    beginning.origin = beginning.start - beginning.start % day_long - s64(life::origin_days) * day_long;
    beginning.now = life::Time((s64(now) - beginning.origin) / 1000);
    beginning.fresh = !s_loaded;
    beginning.seed = mixed(started ^ mixed(u64(actor->m_tNodeID) << 16 | actor->m_tGraphID));
    if (s_loaded)
        beginning.seed = mixed(beginning.seed ^ now);
    s_loaded.reset();

    tell_who_goes_along();
    LifeFacts::Census(work->facts);
    LifeTurns::CensusOfPlaces(world, beginning.now, work->facts);
    s_session.player = player_now(world);
    work->facts.push_back({ 0, s_session.player });
    if (work->saved)
    {
        count_in_the_fallen(*work->saved, work->facts);
        name_the_newborn(work->facts);
        leave_out_the_dismissed(work->facts);
        count_in_what_is_decided(work->facts);
    }
    world.state.reset(); // the job takes it apart

    // What was told while everybody was counted is known by that.
    xr_vector<life::Fact> known;
    LifeFacts::Take(known);
    work->releases = LifeFacts::Releases();
    Msg("* [LIFE] %zu places on %zu levels and %zu facts of who is there were read in %.0f ms",
        world.map->places.size(), world.map->levels.size(), work->facts.size(), milliseconds_since(begun));
    begin_job(work);
    return true;
}

// ---- jobs -----------------------------------------------------------------------------------------------------------

void take_job()
{
    if (!s_session.work || !TaskScheduler->IsFinished(s_session.job))
        return;
    const std::shared_ptr<Work> work = std::exchange(s_session.work, nullptr);
    s_session.job = {};
    s_session.next_event = work->next;
    s_costs.step = work->lasted;

    LifeView::World world = LifeView::Now();
    world.state = work->state;
    LifeView::Show(world);
    if (work->kind != Kind::Step)
    {
        Msg("* [LIFE] %zu people and %zu companies live; %s in %.0f ms", world.state->people.size(),
            world.state->companies.size(), work->kind == Kind::Resume ? "resumed" : "made", work->lasted);
        LifeTurns::Begin(world);
    }
    take_in(work->intents, work->releases, world);
}

void begin_due_job()
{
    if (s_session.work)
        return;
    const life::Time moment = LifeView::Moment();
    if (moment == life::never || (!s_session.leapt && Moments::now() < s_session.next_job))
        return;
    Prof::Zone zone("life.facts");
    const Timed timed(s_meter.facts);
    if (!s_session.leapt && s_session.pending.empty() && s_session.next_event > moment && LifeFacts::Waiting().empty())
    {
        s_session.next_job = Moments::now() + milliseconds{g_pace->between_jobs_idle};
        return;
    }
    s_session.leapt = false;

    auto work = std::make_shared<Work>();
    work->core = s_session.core;
    work->facts = std::exchange(s_session.pending, {});
    LifeFacts::Take(work->facts);
    work->wishes = LifeScript::Wishes();
    work->until = moment;
    work->releases = LifeFacts::Releases();
    if (!s_recorder.file.empty())
        std::ranges::copy(work->facts, std::back_inserter(s_recorder.facts));
    begin_job(std::move(work));
}
} // namespace

// ---- the line of the frame ------------------------------------------------------------------------------------------

namespace
{
// A save older than the record of modes learns them from the scripts when the life goes on already
// (dead_air_x64_mode_restore.script): the rows and stories of the modules are read again, as after a load.
void begin_anew()
{
    if (s_session.work)
        TaskScheduler->Wait(s_session.job);
    take_job();
    const std::shared_ptr<const Saved> saved = Save();
    if (!saved)
        return;
    life::record::Bytes bytes;
    Write(*saved, SaveExtensionChunkIds::LifeZone, bytes.zone);
    Write(*saved, SaveExtensionChunkIds::LifeWorld, bytes.world);
    Write(*saved, SaveExtensionChunkIds::LifeJournal, bytes.journal);
    LifeFacts::Close();
    LifeTurns::End();
    s_session = {.settled = true};
    s_loaded = std::move(bytes);
    begin();
}
} // namespace

void Run()
{
    const CALifeSimulator* const alife = ai().get_alife();
    if (!alife || !alife->initialized() || !g_pGameLevel || !g_pGameLevel->bReady)
        return;
    if (!s_session.settled)
    {
        s_session.settled = true;
        LifeDecisions::Settle();
    }
    if (!s_session.begun && !begin())
        return;
    if (s_session.modes != XMS::ActiveModesCsv())
        begin_anew();

    // Behind the loading screen the life is waited for: the player comes into a world that goes on.
    const bool is_loading = Device.dwPrecacheFrame > 0;
    if (is_loading && s_session.work)
        TaskScheduler->Wait(s_session.job);
    take_job();

    if (const LifeView::World world = LifeView::Now())
    {
        const Moments::time_point now = Moments::now();
        const bool is_unseen = is_loading || now < s_session.dark_until;
        const microseconds whole_share{
            is_loading ? g_pace->share_loading : is_unseen ? g_pace->share_after_leap : g_pace->share};
        s_deadline = now + (is_unseen ? whole_share : microseconds{g_pace->share_of_intents});
        carry_out(world);
        s_deadline = now + whole_share;
        take_turns(world);
        look_at_player(world);
    }
    begin_due_job();
    s_costs.waiting = u32(s_session.queue.size());
    count_frame();
}

void End()
{
    Record(nullptr);
    LifeFacts::Close();
    if (s_session.begun)
        LifeTurns::End();
    if (s_session.settled)
        LifeDecisions::End();
    LifeView::Show({});
    LifeEvidence::Forget();
    s_session = {};
    s_loaded.reset();
    s_costs = {};
    s_meter = {};
}

void Leaped(const u64 passed)
{
    if (!s_session.begun || !passed)
        return;
    s_session.leapt = true;
    s_session.dark_until = Moments::now() + milliseconds{g_pace->dark_for};
}

// ---- saves ----------------------------------------------------------------------------------------------------------

void Loaded(const Chunks& chunks)
{
    life::record::Bytes& bytes = s_loaded.emplace();
    bytes.zone.assign(chunks.zone.begin(), chunks.zone.end());
    bytes.world.assign(chunks.world.begin(), chunks.world.end());
    bytes.journal.assign(chunks.journal.begin(), chunks.journal.end());
}

std::shared_ptr<const Saved> Save()
{
    const LifeView::World& world = LifeView::Now();
    if (!s_session.begun || !world)
        return nullptr;
    auto saved = std::make_shared<Saved>();
    saved->world = world;
    saved->asleep = s_session.asleep;
    // The job that runs only reads its facts; what will come of it is not in the state yet.
    xr_vector<life::Fact>& facts = saved->pending.facts;
    if (s_session.work)
        facts = s_session.work->facts;
    std::ranges::copy(s_session.pending, std::back_inserter(facts));
    std::ranges::copy(LifeFacts::Waiting(), std::back_inserter(facts));
    const life::Time moment = LifeView::Moment();
    for (const u32 intent : LifeFacts::Deserted())
        facts.push_back({ moment, life::fact::Void{ intent } });
    for (const Waiting& waiting : s_session.queue)
    {
        const life::Intent& intent = waiting.intent;
        if (waiting.is_over)
            continue;
        // After the load nobody knows any more whose number it was.
        if (is_about_the_object(intent) && LifeFacts::GoneSince(intent.object, waiting.releases))
            facts.push_back({ moment, life::fact::Void{ intent.number, intent.serial, intent.key } });
        else
            saved->pending.intents.push_back(intent);
    }
    std::ranges::sort(saved->pending.intents, {}, &life::Intent::number);
    return saved;
}

bool Write(const Saved& saved, const u32 chunk, xr_vector<u8>& payload)
{
    std::call_once(saved.written, [&saved] {
        life::record::write(*saved.world.state, saved.pending, *saved.world.rules, *saved.world.map, saved.asleep,
            saved.bytes);
    });
    switch (chunk)
    {
    case SaveExtensionChunkIds::LifeZone: payload = saved.bytes.zone; return true;
    case SaveExtensionChunkIds::LifeWorld: payload = saved.bytes.world; return true;
    case SaveExtensionChunkIds::LifeJournal: payload = saved.bytes.journal; return true;
    default: return false;
    }
}

// ---- tools ----------------------------------------------------------------------------------------------------------

// By the one entrance for whoever leaps over time (level_script.cpp).
void LetPass(const u32 days)
{
    if (ai().get_alife() && days)
        LifeLua::Do("level.change_game_time", days, 0, 0);
}

Costs Cost() { return s_costs; }

xr_vector<u32> Awaited()
{
    xr_vector<u32> numbers;
    for (const Waiting& waiting : s_session.queue)
        if (!waiting.is_over)
            numbers.push_back(waiting.intent.number);
    std::ranges::sort(numbers);
    return numbers;
}

static void write_beside_the_log(const xr_string& name, const xr_vector<u8>& bytes)
{
    if (IWriter* writer = FS.w_open("$logs$", name.c_str()))
    {
        writer->w(bytes.data(), bytes.size());
        FS.w_close(writer);
        Msg("* [LIFE] %zu bytes were written to %s", bytes.size(), name.c_str());
    }
    else
        Msg("! [LIFE] %s cannot be written", name.c_str());
}

// The world as it is when the recording begins goes into a file of its own, `<file>.world`: what the facts are told to.
void Record(const pcstr file)
{
    xr_vector<u8> bytes;
    if (!s_recorder.file.empty())
    {
        life::record::write(s_recorder.facts, bytes);
        write_beside_the_log(s_recorder.file, bytes);
    }
    s_recorder = {};
    if (!file || !*file)
        return;
    s_recorder.file = file;
    if (const LifeView::World& world = LifeView::Now())
    {
        life::record::write(*world.state, *world.rules, *world.map, bytes);
        write_beside_the_log(s_recorder.file + ".world", bytes);
    }
}
} // namespace LifeGame

namespace LifeTurns
{
void Begin(const LifeView::World&) { LifeLua::Forget(); }
void End() { LifeLua::Forget(); }
} // namespace LifeTurns

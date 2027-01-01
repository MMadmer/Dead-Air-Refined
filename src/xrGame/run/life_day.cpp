// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The day of people on the player's level (LIFE.md, 10): the seat the life has for somebody becomes a job of the
// scripts (dead_air_x64_life_day.script), and the job a script gave him becomes his seat in the record.

#include "pch_script.h"

#include "alife/life_facts.h"
#include "alife/life_seats.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/ai_space.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/detail_path_manager.h"
#include "creature/movement_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"

#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <span>

namespace LifeDay
{
namespace
{
using life::Index;
using life::Person;
using LifeSeats::JobClass;

constexpr pcstr job_names[]{"campfire", "sleep", "animpoint", "sniper", "camper", "guard", "point", "walker",
    "collector", "patrol", "home", "surge", "exclusive"};
static_assert(std::size(job_names) == size_t(JobClass::Count));

struct Told
{
    life::Serial serial = life::nobody;
    u8 generation = 0;
};

struct Followed
{
    std::weak_ptr<const life::Map> map;
    u32 number = 0;            // grows with every map, for what the scripts keep of its seats
    life::Time moment = life::never;
    Index next = 0;            // whose job is looked at next
    xr_map<u16, Told> told;    // by the object, what was said of which generation
};
Followed s_followed;

struct Pace
{
    u32 people, asked, hour;
    life::Time leap;

    void Read(const Tuning::Section& in)
    {
        in(people, "people", 1);
        in(asked, "asked", 1);
        in(leap, "leap", 0, 600'000);
        leap *= life::minute;
        in(hour, "hour", 0, 23);
    }
};
const Tuning::Table<Pace> g_seats_pace{"engine_life_pace_seats"};

struct Sight
{
    float chest, at_hand, beside, far_away, half_of_view;

    void Read(const Tuning::Section& in)
    {
        in(chest, "chest");
        in(at_hand, "at_hand", EPS);
        in(beside, "beside");
        in(far_away, "far_away");
        in(half_of_view, "half_of_view", -1.f, 1.f);
    }
};
const Tuning::Table<Sight> g_sight{"engine_life_unseen"};

void follow(const LifeView::World& world)
{
    if (s_followed.map.lock() == world.map)
        return;
    s_followed = {world.map, s_followed.number + 1};
}

// Somebody living whose company stays at a place.
const Person* at_home(const u16 object)
{
    const LifeView::World& world = LifeView::Now();
    const Person* const person = LifeView::Person(object);
    if (!person || !person->alive() || person->company >= world.state->companies.size())
        return nullptr;
    const life::Company& company = world.state->companies[person->company];
    return company.way == life::Way::Stays && company.place != life::none ? person : nullptr;
}

const life::Activity* activity_of(const Person* const person)
{
    if (!person)
        return nullptr;
    const auto& all = LifeView::Now().rules->activities;
    return person->activity < all.size() ? &all[person->activity] : nullptr;
}

bool has(const u32 mask, const u32 bit) { return mask >> bit & 1; }

life::SeatKind kind_of(const u32 seat, const JobClass job)
{
    const auto& seats = LifeView::Now().map->seats;
    return seat < seats.size() ? seats[seat].kind : LifeSeats::SeatOf(job);
}

// ---- asked by the script --------------------------------------------------------------------------------------------

bool lives() { return bool(LifeView::Now()); }

u32 number_of_map()
{
    if (!LifeView::Now())
        return 0;
    follow(LifeView::Now());
    return s_followed.number;
}

bool is_base(const pcstr function) { return function && LifeDecisions::IsBase(function); }

pcstr class_of(const pcstr job_section) { return job_names[u32(LifeSeats::ClassOf(job_section))]; }

int activity_named(const pcstr name)
{
    if (!LifeView::Now() || !name)
        return -1;
    const auto& all = LifeView::Now().rules->activities;
    const auto found = std::ranges::find_if(all, [name](const life::Activity& a) { return a.name == name; });
    return found == all.end() ? -1 : int(found - all.begin());
}

// The seat of the terrain that was read from that way, the `number`th of several of one way, from 0; -1 none.
int seat_of(const u16 terrain, const pcstr way, u32 number)
{
    const Index place = LifeView::Place(terrain);
    if (!LifeView::Now() || place == life::none || !way || !*way)
        return -1;
    const life::Map& map = *LifeView::Now().map;
    const u32 name = crc32(way, u32(xr_strlen(way)));
    const std::span<const life::Seat> seats = map.seats_at(place);
    for (size_t i = 0; i < seats.size(); ++i)
        if (seats[i].name == name && !number--)
            return int(map.places[place].first_seat + i);
    return -1;
}

// Whose the seat is by the life; -1 nobody's.
int holder_of(const int seat)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || seat < 0 || size_t(seat) >= world.state->seats.size() || world.state->seats[seat] == life::nobody)
        return -1;
    const Index person = world.state->person(world.state->seats[seat]);
    return person == life::none ? -1 : world.state->people[person].object;
}

int seat_for(const u16 object)
{
    const Person* const person = at_home(object);
    return person && person->seat != ~0u ? int(person->seat) : -1;
}

int activity_for(const u16 object)
{
    const Person* const person = at_home(object);
    return activity_of(person) ? person->activity : -1;
}

// How well an occupation goes with a job: 0 not at all, 1 by its seat, 2 by its scheme too.
u32 fits(const int activity, const int seat, const pcstr job_section)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || activity < 0 || size_t(activity) >= world.rules->activities.size())
        return 0;
    const life::Activity& does = world.rules->activities[activity];
    const JobClass job = LifeSeats::ClassOf(job_section);
    if (!has(does.seats, u32(kind_of(u32(seat), job))))
        return 0;
    return has(does.schemes, u32(job)) ? 2 : 1;
}

bool sleeps(const u16 object)
{
    const life::Activity* const does = activity_of(at_home(object));
    return does && does->show == life::Show::Sleeps;
}

// It is the time to sleep of somebody who has a counter or gives orders: he may leave a job of his own for it.
bool rests(const u16 object)
{
    const Person* const person = at_home(object);
    const life::Activity* const does = activity_of(person);
    return does && does->show == life::Show::Sleeps && person->marks & (life::Marks::Service | life::Marks::Leads);
}

// Seconds since his occupation began at the terrain; -1 when it has not, or he is not there.
int settled_for(const u16 object, const u16 terrain)
{
    const Person* const person = at_home(object);
    if (!activity_of(person) || LifeView::Now().state->companies[person->company].place != LifeView::Place(terrain))
        return -1;
    const life::Time now = LifeView::Moment();
    return now != life::never && now >= person->from ? int(now - person->from) : -1;
}

// Whether the player could see somebody who stands there: near enough, before the camera or beside it, no wall between.
bool in_view(const Fvector& feet)
{
    Fvector to = feet;
    to.y += g_sight->chest;
    to.sub(Device.vCameraPosition);
    const float distance = to.magnitude();
    if (distance < g_sight->at_hand)
        return true;
    to.div(distance);
    if (distance > g_sight->far_away ||
        (distance > g_sight->beside && to.dotproduct(Device.vCameraDirection) < g_sight->half_of_view))
        return false;
    return !Level().ObjectSpace.RayTest(Device.vCameraPosition, to, distance, collide::rqtStatic, nullptr, nullptr);
}

// Puts somebody to a spot with his face to a direction, at once.
void put(CScriptGameObject* const npc, const Fvector& position, const Fvector& direction)
{
    CAI_Stalker* const person = npc ? smart_cast<CAI_Stalker*>(&npc->object()) : nullptr;
    if (!person || !person->g_Alive())
        return;
    auto& movement = person->movement();
    Fmatrix where = person->XFORM();
    if (Fvector ahead{direction.x, 0.f, direction.z}; ahead.square_magnitude() > EPS_L)
    {
        const float heading = ahead.getH();
        where.setHPB(heading, 0.f, 0.f);
        movement.m_body.current.yaw = movement.m_body.target.yaw = angle_normalize_signed(-heading);
        movement.m_body.current.pitch = movement.m_body.target.pitch = 0.f;
        movement.m_head.current = movement.m_head.target = movement.m_body.current;
    }
    where.c = position;
    movement.detail().make_inactual();
    if (person->animation_movement_controlled())
        person->destroy_anim_mov_ctrl();
    person->ForceTransform(where);
}

// ---- told to the life -----------------------------------------------------------------------------------------------

bool goes_with(const life::Activity& does, const life::SeatKind kind, const JobClass job)
{
    return has(does.schemes, u32(job)) && has(does.seats, u32(kind));
}

// What somebody does who has such a job: what he was about if it goes with it, else the first of this hour that does.
u8 occupation(const Person& person, const u32 seat, const JobClass job)
{
    const xr_vector<life::Activity>& all = LifeView::Now().rules->activities;
    const life::SeatKind kind = kind_of(seat, job);
    if (person.activity < all.size() && goes_with(all[person.activity], kind, job))
        return person.activity;
    const life::Time now = LifeView::Moment();
    const u32 hour = now == life::never ? g_seats_pace->hour : life::hour_of(now);
    for (const bool by_seat : {true, false})
        for (size_t i = 0; i < all.size() && i < life::none8; ++i)
        {
            const life::Activity& does = all[i];
            const bool his = person.calling >= life::Limits::callings || does.callings[person.calling] > 0;
            if (his && has(does.hours, hour) && !does.ill && !does.emission &&
                (by_seat ? goes_with(does, kind, job) : has(does.schemes, u32(job))))
                return u8(i);
        }
    return life::none8;
}

void look_at(const Person& person)
{
    // Once for what he was told last: whether the life took it is its own affair.
    const auto known = s_followed.told.find(person.object);
    if (known != s_followed.told.end() && known->second.serial == person.serial &&
        known->second.generation == person.generation)
        return;

    if (!LifeLua::Ask("dead_air_x64_life_day.sits", 2, person.object))
        return;
    lua_State* const L = GEnv.ScriptEngine->lua();
    const bool has_job = lua_type(L, -1) == LUA_TSTRING;
    const JobClass job = has_job ? LifeSeats::ClassOf(lua_tostring(L, -1)) : JobClass::Count;
    const int said = lua_type(L, -2) == LUA_TNUMBER ? int(lua_tonumber(L, -2)) : -1;
    lua_pop(L, 2);
    if (!has_job)
        return;

    const u32 seat = said < 0 ? ~0u : u32(said);
    const bool on_the_ground = person.seat == ~0u && kind_of(seat, job) == life::SeatKind::Ground;
    if ((person.seat == seat || on_the_ground) && person.activity != life::none8)
        return;
    s_followed.told[person.object] = {person.serial, person.generation};
    LifeFacts::Tell(life::fact::Seated{person.object, seat, occupation(person, seat, job)});
}
} // namespace
} // namespace LifeDay

LifeCarry::Carried LifeCarry::Carry(const Order& order, const life::intent::Do&)
{
    CSE_ALifeDynamicObject* const person = order.object;
    if (!person || !person->cast_human_abstract())
        return Carried::Void;
    // The state is what he does while he is far away. Near the player he takes a job for it, at the latest on the next
    // turn of his terrain: whoever talks or fights now is asked again there.
    if (ai().get_level_graph() && ai().game_graph().valid_vertex_id(person->m_tGraphID) &&
        ai().game_graph().vertex(person->m_tGraphID)->level_id() == ai().level_graph().level_id())
        LifeLua::Do("dead_air_x64_life_day.changed", person->ID);
    return Carried::Done;
}

void LifeTurns::Day(const LifeView::World& world, const Spent spent)
{
    using namespace LifeDay;
    follow(world);

    const life::Time now = LifeView::Moment();
    if (now != life::never && s_followed.moment != life::never && now > s_followed.moment + g_seats_pace->leap)
        LifeLua::Do("dead_air_x64_life_day.leapt");
    s_followed.moment = now;

    const u32 rows = g_seats_pace->people, most = g_seats_pace->asked;
    const xr_vector<life::Person>& people = world.state->people;
    u32 asked = 0;
    for (u32 i = 0; i < std::min(rows, u32(people.size())) && asked < most && !spent(); ++i)
    {
        if (s_followed.next >= people.size())
            s_followed.next = 0;
        const life::Person& person = people[s_followed.next++];
        if (!(person.marks & life::Marks::Online) || !at_home(person.object))
            continue;
        look_at(person);
        ++asked;
    }
}

struct LifeDayExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeDayExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("day_lives", &LifeDay::lives),
        def("day_world", &LifeDay::number_of_map),
        def("day_base", &LifeDay::is_base),
        def("day_class", &LifeDay::class_of),
        def("day_activity", &LifeDay::activity_named),
        def("day_seat", &LifeDay::seat_of),
        def("day_holder", &LifeDay::holder_of),
        def("day_wish", &LifeDay::seat_for),
        def("day_does", &LifeDay::activity_for),
        def("day_fits", &LifeDay::fits),
        def("day_sleeps", &LifeDay::sleeps),
        def("day_rests", &LifeDay::rests),
        def("day_settled", &LifeDay::settled_for),
        def("day_in_view", &LifeDay::in_view),
        def("day_place", &LifeDay::put)
    ];
}

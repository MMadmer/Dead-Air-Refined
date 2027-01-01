// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The acts of companies that are performed near the player: dead_air_x64_life_acts.script plays them. Here are the way
// there and back, who asks the player for a toll, whom a task of the player binds, and the shots of a far fight.

#include "pch_script.h"
#include "run/life_carry.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/life_facts.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/ai_space.h"
#include "creature/enemy_manager.h"
#include "object/HudSound.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "run/life_lua.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Render.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrScriptEngine/script_engine.hpp"

#include <algorithm>
#include <cstring>
#include <ranges>

namespace LifeActs
{
namespace
{
using life::Index;

// Answers 1: it has begun, 2: not yet, 0: nothing can come of it.
constexpr pcstr script_begin = "dead_air_x64_life_acts.begin";

// ---- a fight beyond the online radius -------------------------------------------------------------------------------

struct Hearing
{
    float farthest, height, astray, rounds_a_minute, fewest_rounds_a_minute;
    u32 of_company, shooters, waiting, too_late;
    Fvector2 apart;
    Ivector2 round, bursts, burst_rounds, between_bursts;

    void Read(const Tuning::Section& in)
    {
        in(farthest, "farthest");
        in(height, "height");
        in(of_company, "of_company");
        in(shooters, "shooters");
        in(round, "round", 1, 3'600'000);
        in(apart, "apart");
        in(astray, "astray");
        in(bursts, "bursts", 0, 100);
        in(burst_rounds, "burst_rounds", 0, 100);
        in(between_bursts, "between_bursts", 0, 3'600'000);
        in(rounds_a_minute, "rounds_a_minute");
        in(fewest_rounds_a_minute, "fewest_rounds_a_minute", 1.f);
        in(waiting, "waiting");
        in(too_late, "too_late");
    }
};
const Tuning::Table<Hearing> g_hearing{"engine_far_fight"};

struct FlashLook
{
    Fvector2 night;
    u32 lasts;
    float range;
    Fvector color;

    void Read(const Tuning::Section& in)
    {
        in(night, "night");
        in(lasts, "lasts");
        in(range, "range", EPS);
        in(color, "color");
    }
};
const Tuning::Table<FlashLook> g_flash{"engine_far_fight_flash"};

struct Gun
{
    shared_str section;
    HUD_SOUND_COLLECTION_LAYERED voice;
};

struct FarShot
{
    u32 at;
    shared_str section;
    Fvector from;
};

struct Flash
{
    ref_light light;
    u32 until = 0;
};

struct FarFight
{
    xr_vector<std::unique_ptr<Gun>> guns;
    xr_vector<FarShot> shots;
    Flash flashes[3];
};
// Not destroyed at the end of the program, when sound and render are gone: the script calls forget() when a level
// is left.
FarFight* s_far{};

// What he would shoot with: the heaviest of his weapons with a voice of its own. A silenced one is not heard far.
shared_str weapon_of(const CALifeObjectRegistry& objects, const u16 person)
{
    shared_str heaviest;
    s32 slot = -1;
    const CSE_ALifeDynamicObject* const body = objects.object(person, true);
    if (!body)
        return heaviest;
    for (const u16 id : body->children)
    {
        const auto* const weapon = smart_cast<const CSE_ALifeItemWeapon*>(objects.object(id, true));
        if (!weapon || weapon->m_addon_flags.test(CSE_ALifeItemWeapon::eWeaponAddonSilencer))
            continue;
        const pcstr section = weapon->s_name.c_str();
        if (!pSettings->line_exist(section, "snd_shoot"))
            continue;
        if (const s32 its = pSettings->read_if_exists<s32>(section, "slot", 0); its > slot)
        {
            slot = its;
            heaviest = weapon->s_name;
        }
    }
    return heaviest;
}

struct Shooter
{
    shared_str weapon;
    u8 side;
};

xr_vector<Shooter> shooters_of(const LifeView::World& world, const life::Fight& fight)
{
    const u32 most_of_company = g_hearing->of_company;
    const life::State& state = *world.state;
    const CALifeObjectRegistry& objects = ai().alife().objects();
    xr_vector<Shooter> found;
    for (u8 side = 0; side < 2; ++side)
        for (const Index one : fight.sides[side])
        {
            if (one >= state.companies.size() || state.companies[one].family != life::none8)
                continue;
            Index i = state.companies[one].first;
            for (u32 count = 0; i != life::none && count < most_of_company; i = state.people[i].next)
                if (shared_str weapon = weapon_of(objects, state.people[i].object); weapon)
                {
                    found.push_back({std::move(weapon), side});
                    ++count;
                }
        }
    return found;
}

void hear(const LifeView::World& world, const life::intent::Heard& what)
{
    const CActor* const actor = Actor();
    if (!actor || !what.shooters || what.vertex >= world.map->vertices.size())
        return;
    const life::Vertex& vertex = world.map->vertices[what.vertex];
    if (vertex.level >= world.map->levels.size() ||
        xr_strcmp(world.map->levels[vertex.level].name.c_str(), Level().name().c_str()))
        return;
    const Fvector place = Fvector().set(vertex.x, vertex.y + g_hearing->height, vertex.z);
    // Nearer the companies come online and shoot themselves.
    const float distance = actor->Position().distance_to(place);
    if (distance < ai().alife().online_distance() || distance > g_hearing->farthest)
        return;
    const auto fight = std::ranges::find(world.state->fights, what.vertex, &life::Fight::vertex);
    if (fight == world.state->fights.end())
        return;
    xr_vector<Shooter> shooters = shooters_of(world, *fight);
    if (shooters.empty())
        return;
    if (!s_far)
        s_far = xr_new<FarFight>();

    // A round of the fight in the time it takes on the game's clock.
    const float speed = std::max(Level().GetGameTimeFactor(), 0.1f);
    const Hearing& heard = *g_hearing;
    const s32 length =
        std::clamp(s32(float(world.rules->limit.round) * 1000.f / speed), heard.round.x, heard.round.y);
    const u32 count = std::min({u32(what.shooters), u32(shooters.size()), heard.shooters});
    const float angle = Random.randF(PI_MUL_2), apart = Random.randF(heard.apart.x, heard.apart.y);
    for (u32 n = 0; n < count; ++n)
    {
        const size_t which = size_t(Random.randI(s32(shooters.size())));
        const Shooter shooter = shooters[which];
        shooters.erase(shooters.begin() + which);
        const pcstr section = shooter.weapon.c_str();
        const bool automatic = strstr(pSettings->read_if_exists<pcstr>(section, "fire_modes", ""), "-1") != nullptr;
        const float rpm = pSettings->read_if_exists<float>(section, "rpm", heard.rounds_a_minute);
        const u32 pause = u32(60'000.f / std::max(rpm, heard.fewest_rounds_a_minute));
        const float side = shooter.side ? -apart : apart;
        const Fvector from = Fvector().set(place.x + side * _cos(angle) + Random.randFs(heard.astray), place.y,
            place.z + side * _sin(angle) + Random.randFs(heard.astray));

        u32 at = Device.dwTimeGlobal + u32(Random.randI(length));
        for (s32 bursts = Random.randI(heard.bursts.x, heard.bursts.y + 1); bursts > 0; --bursts)
        {
            const s32 rounds = automatic ? Random.randI(heard.burst_rounds.x, heard.burst_rounds.y + 1) : 1;
            for (s32 i = 0; i < rounds && s_far->shots.size() < heard.waiting; ++i)
                s_far->shots.push_back({at + u32(i) * pause, shooter.weapon, from});
            at += u32(rounds) * pause + u32(Random.randI(heard.between_bursts.x, heard.between_bursts.y));
        }
    }
}

// Heard by the player alone: whoever else is there takes part. The engine delays it by its distance and minds the walls
// and the wind.
Gun& gun_of(const shared_str& section)
{
    if (const auto known = std::ranges::find_if(s_far->guns, [&](const auto& gun) { return gun->section == section; });
        known != s_far->guns.end())
        return **known;
    Gun& gun = *s_far->guns.emplace_back(std::make_unique<Gun>());
    gun.section = section;
    gun.voice.LoadSound(section.c_str(), "snd_shoot", "sndShot", false, HudSoundUse(sg_Undefined, "shot"));
    gun.voice.LoadAround(pSettings, section.c_str(), "snd_shoot", "sndShot",
        pSettings->read_if_exists<pcstr>(section, "snd_shoot_layers", nullptr));
    return gun;
}

void light_up(const Fvector& from, const u32 now)
{
    const auto dark = std::ranges::find(s_far->flashes, 0u, &Flash::until);
    if (dark == std::end(s_far->flashes))
        return;
    if (!dark->light)
    {
        dark->light = GEnv.Render->light_create();
        dark->light->set_type(IRender_Light::POINT);
        dark->light->set_shadow(false);
        dark->light->set_range(g_flash->range);
        dark->light->set_color(g_flash->color.x, g_flash->color.y, g_flash->color.z);
    }
    dark->light->set_position(from);
    dark->light->set_active(true);
    dark->until = now + g_flash->lasts;
}

void play_far()
{
    if (!s_far)
        return;
    const u32 now = Device.dwTimeGlobal;
    for (Flash& flash : s_far->flashes)
        if (flash.until && now >= flash.until)
        {
            flash.light->set_active(false);
            flash.until = 0;
        }
    if (s_far->shots.empty())
        return;
    const float hour = env::frame().weather.clock / 3600.f;
    const bool night = hour >= g_flash->night.x || hour < g_flash->night.y;
    std::erase_if(s_far->shots, [&](const FarShot& shot) {
        if (now < shot.at)
            return false;
        if (now - shot.at < g_hearing->too_late)
        {
            gun_of(shot.section).voice.PlaySound("sndShot", shot.from, nullptr, false);
            if (night)
                light_up(shot.from, now);
        }
        return true;
    });
}

// ---- a toll asked of the player -------------------------------------------------------------------------------------

struct TollRules
{
    float watched, near_enough, waits;
    u32 people, hold_for;
    life::Time asked_again, refused_for;
    s32 debtor, rounded_to;

    void Read(const Tuning::Section& in)
    {
        in(people, "people");
        in(watched, "watched");
        in(near_enough, "near_enough");
        in(hold_for, "hold_for");
        in(waits, "waits");
        in(asked_again, "asked_again", 0, 10'000);
        asked_again *= life::hour;
        in(refused_for, "refused_for", 0, 600'000);
        refused_for *= life::minute;
        in(debtor, "debtor");
        in(rounded_to, "rounded_to", 1);
    }
};
const Tuning::Table<TollRules> g_toll{"engine_life_toll"};

// The walks through the companies and the offers.
struct Pace
{
    u32 companies, offers, again;

    void Read(const Tuning::Section& in)
    {
        in(companies, "companies", 1);
        in(offers, "offers", 1);
        in(again, "again");
    }
};
const Tuning::Table<Pace> g_pace{"engine_life_pace_player"};

struct Asked
{
    u32 company; // key
    life::Time until;
    bool peace; // he has paid or was let through
};
xr_vector<Asked> s_asked;

// Tables are walked a part in each frame.
struct Walk
{
    u32 at = 0;
    u32 next = 0;
};
Walk s_companies, s_offers;

// Its purpose is to stand on the road and take money, and he is one of those it takes from.
bool takes_from_player(const LifeView::World& world, const life::Company& company)
{
    using namespace life::Flags;
    const life::State& state = *world.state;
    const life::Rules& rules = *world.rules;
    const u32 communities = u32(rules.communities.size());
    const u8 his = state.player.community;
    if (!(company.flags & Online) || company.flags & (Hides | Stranger | Led | Player | Home | Held | Foreign) ||
        company.way != life::Way::Stays || company.family != life::none8 || company.object == 0xffff ||
        company.count < g_toll->people || company.outing >= rules.outings.size() ||
        rules.outings[company.outing].kind != life::OutingKind::Toll ||
        company.community >= communities || his >= communities || his == company.community)
        return false;
    return rules.pair(company.community, his).kind == life::PairKind::Prey &&
        state.relations[size_t(company.community) * communities + his].value < rules.limit.hostile_below;
}

s32 toll_of_player(const LifeView::World& world, const life::Company& company)
{
    const life::State& state = *world.state;
    for (Index i = company.first; i != life::none; i = state.people[i].next)
        if (life::read::tie(state, i, life::the_player) >= g_toll->debtor)
            return 0; // nobody robs whom he owes his life to
    const s32 purse = s32(std::min<u32>(Actor()->get_money(), 1'000'000'000));
    const s32 fee = world.rules->outings[company.outing].pay;
    const s32 step = g_toll->rounded_to;
    return (fee > 0 ? std::min(purse, fee) : life::part(purse, world.rules->limit.toll)) / step * step;
}

Asked* asked_by(const LifeView::World& world, const u32 company)
{
    const life::Time now = LifeView::Moment();
    std::erase_if(s_asked, [&](const Asked& one) { return one.until <= now; });
    if (const auto it = std::ranges::find(s_asked, company, &Asked::company); it != s_asked.end())
        return &*it;
    // Of what was paid before the game was loaded the journal knows.
    const Index index = world.state->company_keyed(company);
    if (index == life::none)
        return nullptr;
    for (const life::Entry& entry : world.state->journal | std::views::reverse)
    {
        if (entry.time + g_toll->asked_again <= now)
            break;
        if (entry.kind != life::EntryKind::PaidToll || entry.who != life::the_player)
            continue;
        for (Index i = world.state->companies[index].first; i != life::none; i = world.state->people[i].next)
            if (world.state->people[i].serial == entry.whom)
            {
                s_asked.push_back({company, entry.time + g_toll->asked_again, true});
                return &s_asked.back();
            }
    }
    return nullptr;
}

void ask_player(const LifeView::World& world, const life::Company& company, const CActor& actor)
{
    if (!takes_from_player(world, company))
        return;
    const CSE_ALifeDynamicObject* const squad = ai().alife().objects().object(company.object, true);
    const float distance = squad ? squad->Position().distance_to(actor.Position()) : flt_max;
    if (distance > g_toll->watched)
        return;
    const Asked* const before = asked_by(world, company.key);
    // They do not shoot at whom they mean to ask, nor at whom they have let through.
    if ((before && !before->peace) || !HeldFire::hold(company.object, HeldFire::player, g_toll->hold_for) || before ||
        distance > g_toll->near_enough)
        return;
    const u16 place = company.place < world.map->places.size() ? world.map->places[company.place].object : u16(0xffff);
    const double answer = LifeLua::Number(script_begin, 0., pcstr("toll"), company.object, HeldFire::player,
        double(g_toll->waits), place, toll_of_player(world, company), true);
    if (answer != 2.)
        s_asked.push_back(
            {company.key, LifeView::Moment() + (answer == 1. ? g_toll->asked_again : g_toll->refused_for), false});
}

void look_for_tolls(const LifeView::World& world, const LifeTurns::Spent spent)
{
    const u32 most = g_pace->companies;
    const CActor* const actor = Actor();
    if (Device.dwTimeGlobal < s_companies.next || !actor || !actor->g_Alive())
        return;
    const xr_vector<life::Company>& companies = world.state->companies;
    for (u32 n = 0; n < most && s_companies.at < companies.size(); ++n, ++s_companies.at)
    {
        if (spent())
            return;
        ask_player(world, companies[s_companies.at], *actor);
    }
    if (s_companies.at >= companies.size())
        s_companies = {0, Device.dwTimeGlobal + g_pace->again};
}

// ---- whom a task of the player binds --------------------------------------------------------------------------------

void tell_of(const life::State& state, const life::Offer& offer)
{
    if (offer.over)
        return;
    if (offer.kind == life::OfferKind::Escort && offer.taken)
    {
        const Index company = state.company_keyed(offer.about);
        if (company != life::none && state.companies[company].flags & life::Flags::Online)
            LifeLua::Do("dead_air_x64_life_acts.escort", state.companies[company].object);
    }
    else if (offer.kind == life::OfferKind::Captive)
    {
        const Index person = state.person(offer.about);
        const Index company = person == life::none ? life::none : state.people[person].company;
        if (company == life::none || state.people[person].object == 0xffff)
            return;
        // On his way to where he will be held he walks as anybody does.
        const bool held = life::read::captive(state, offer.about);
        if (!held || state.companies[company].way == life::Way::Stays)
            LifeLua::Do("dead_air_x64_life_acts.captive", state.people[person].object, !held);
    }
}

void look_at_offers(const LifeView::World& world, const LifeTurns::Spent spent)
{
    const u32 most = g_pace->offers;
    if (Device.dwTimeGlobal < s_offers.next)
        return;
    const xr_vector<life::Offer>& offers = world.state->offers;
    for (u32 n = 0; n < most && s_offers.at < offers.size(); ++n, ++s_offers.at)
    {
        if (spent())
            return;
        tell_of(*world.state, offers[s_offers.at]);
    }
    if (s_offers.at >= offers.size())
        s_offers = {0, Device.dwTimeGlobal + g_pace->again};
}

// ---- for the script -------------------------------------------------------------------------------------------------

void forget()
{
    xr_delete(s_far);
    s_asked.clear();
    s_companies = {};
    s_offers = {};
    HeldFire::forget();
}

bool hold(const u32 squad, const u32 other, const float seconds)
{
    return HeldFire::hold(u16(squad), u16(other), u32(std::max(seconds, 0.f) * 1000.f));
}
bool held(const u32 squad, const u32 other) { return HeldFire::held(u16(squad), u16(other)); }
void let_go(const u32 squad, const u32 other) { HeldFire::let_go(u16(squad), u16(other)); }

// What came of a demand made of the player. In peace: he has paid or was let through, and they keep to it while they
// stand there. Not in peace: they have not come to ask it, and may yet.
void asked(const u32 squad, const bool in_peace)
{
    const life::Company* const company = LifeView::Squad(u16(squad));
    if (!company)
        return;
    std::erase_if(s_asked, [&](const Asked& one) { return one.company == company->key; });
    if (in_peace)
        s_asked.push_back({company->key, LifeView::Moment() + g_toll->asked_again, true});
}

constexpr u16 told(const u32 object) { return object ? u16(object) : u16(0xffff); } // the player is 0 in the scripts

void paid(const u32 object, const u32 squad, const u32 money, const bool toll)
{
    LifeFacts::Tell(life::fact::Paid{told(object), u16(squad), s32(money), toll});
}
void helped(const u32 object, const u32 by) { LifeFacts::Tell(life::fact::Helped{u16(object), told(by)}); }

pcstr name_of(const life::intent::Act act)
{
    using enum life::intent::Act;
    switch (act)
    {
    case Toll: return "toll";
    case Guest: return "guest";
    case Treat: return "treat";
    case HandOver: return "hand_over";
    case Assault: return "assault";
    default: return "greet";
    }
}
} // namespace

LifeCarry::Carried perform(const LifeCarry::Order& order, const life::intent::Perform& what)
{
    using LifeCarry::Carried;
    using life::intent::Act;
    if (!order.object)
        return Carried::Void;
    const u16 squad = order.object->ID;
    const LifeView::World& world = order.world;
    switch (what.act)
    {
    case Act::Truce: HeldFire::renew(squad, what.other); return Carried::Done;
    case Act::TruceOver: HeldFire::let_go(squad, what.other); return Carried::Done;
    case Act::Release:
        LifeLua::Do("dead_air_x64_life_acts.release", squad);
        HeldFire::let_go(squad, HeldFire::anybody);
        return Carried::Done;
    default: break;
    }
    // Far away the core has done with it by numbers. An assault begins there and comes nearer.
    if (what.act != Act::Assault && !order.object->m_bOnline)
        return Carried::Void;

    const life::Time now = LifeView::Moment();
    const double left = what.until > now ? double(what.until - now) / std::max(Level().GetGameTimeFactor(), 0.1f) : 0.;
    const life::Company* const other = LifeView::Squad(what.other);
    const bool pays = !other || other->community >= world.rules->communities.size() ||
        world.rules->communities[other->community].pays_toll;
    const u16 place = what.place < world.map->places.size() ? world.map->places[what.place].object : u16(0xffff);
    const double answer =
        LifeLua::Number(script_begin, 0., name_of(what.act), squad, what.other, left, place, what.amount, pays);
    return answer == 1. ? Carried::Done : answer == 2. ? Carried::Later : Carried::Void;
}

void turn(const LifeView::World& world, const LifeTurns::Spent spent)
{
    play_far();
    if (!spent())
        look_for_tolls(world, spent);
    if (!spent())
        look_at_offers(world, spent);
}
} // namespace LifeActs

namespace LifeCarry
{
Carried Carry(const Order& order, const life::intent::Perform& what) { return LifeActs::perform(order, what); }

Carried Carry(const Order& order, const life::intent::Heard& what)
{
    LifeActs::hear(order.world, what);
    return Carried::Done;
}
} // namespace LifeCarry

namespace LifeTurns
{
void Acts(const LifeView::World& world, const Spent spent) { LifeActs::turn(world, spent); }
} // namespace LifeTurns

struct LifeActsExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeActsExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("acts_forget", &LifeActs::forget),
        def("acts_hold", &LifeActs::hold),
        def("acts_held", &LifeActs::held),
        def("acts_let_go", &LifeActs::let_go),
        def("acts_asked", &LifeActs::asked),
        def("acts_paid", &LifeActs::paid),
        def("acts_helped", &LifeActs::helped)
    ];
}

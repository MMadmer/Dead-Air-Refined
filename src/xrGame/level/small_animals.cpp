// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/small_animals.h"

#include "base/ai_space.h"
#include "level/da_ai.h"
#include "level/Level_Bullet_Manager.h"
#include "object/entity_alive.h"
#include "object/Level.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrCDB/xr_area.h"
#include "xrCommon/xr_fnv.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/Environment.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/env/Weather.h"

#include <format>

namespace
{
constexpr u32 a_second = 1000, between_frights = 250; // ms
constexpr float game_minute = 60'000, game_hour = 3'600'000; // ms
// A cell is looked over by a grid of points, so that a nook wider than three metres is not missed; the order is its own.
constexpr u32 points_along = 12, points_in_cell = points_along * points_along;
constexpr u32 between_points = 89; // has no common divisor with their number
constexpr u32 most_tried = 4; // places of a cell that suit
// Metres of our own.
constexpr float looks_anew = 8; // the way the camera goes between two searches of the cells
constexpr float sight = 30; // nearer than this no flock appears before the player's eyes
constexpr float deserted = 8; // nobody is so near to where one appears
constexpr float body_moved = 15;
// The high cover at or below which the AI takes a node for indoors ("indoor_cover_max" of [ai_tactics]).
constexpr float closed_in = 0.35f;

effects::Player& crowd_player() { return g_pGamePersistent->Effects().player(); }
ALife::_TIME_ID minutes_of_game(const float count) { return ALife::_TIME_ID(count * game_minute); }
} // namespace

SmallAnimals::SmallAnimals()
{
    if (g_pGamePersistent->HasEffects() && pSettings->section_exist("animals"))
    {
        const shared_str level = Level().name();
        m_level = xr_fnv32(level.c_str());
        u32 flocks = 0;
        for (const auto& [name, section] : pSettings->r_section("animals").Data)
        {
            std::string mistake;
            std::optional<Animals::Kind> kind = Animals::Kind::read(*pSettings, section.c_str(), mistake);
            if (!kind)
            {
                Msg("! [animals] '%s' is left out: [%s] %s", name.c_str(), section.c_str(), mistake.c_str());
                continue;
            }
            if (!kind->lives_on(level.c_str()))
                continue;
            // The name says what it is made of: a kind that has been changed is another effect.
            std::string text = kind->effect_text();
            std::string effect = std::format("small_animals_{}_{:08x}", name.c_str(), xr_fnv32(text));
            effects::Bank& bank = g_pGamePersistent->Effects().bank();
            bank.write(effect, std::move(text));
            bank.prepare(effect);
            flocks += kind->most;
            m_kinds.push_back({std::move(*kind), xr_fnv32(name.c_str()), std::move(effect)});
        }
        m_flocks.reserve(flocks);
        m_quiets.reserve(64);
        m_looks.reserve(256);
    }
    if (m_kinds.empty())
        m_wake = u32(-1);
}

SmallAnimals::~SmallAnimals()
{
    for (const Flock& flock : m_flocks)
        crowd_player().remove(flock.effect);
}

bool SmallAnimals::HasRoom(const u32 kind) const
{
    return u32(std::ranges::count(m_flocks, kind, &Flock::kind)) < m_kinds[kind].kind.most;
}

bool SmallAnimals::IsTaken(const u32 key) const
{
    return std::ranges::contains(m_flocks, key, &Flock::key) || std::ranges::contains(m_quiets, key, &Quiet::key);
}

void SmallAnimals::Update()
{
    const u32 now = Device.dwTimeGlobal;
    if (now < m_wake)
        return;
    if (now >= m_next_second)
    {
        m_next_second = now + a_second;
        const bool changed = Weigh();
        Tend();
        Gather();
        if (changed || m_looked_from.distance_to_sqr(Device.vCameraPosition) > looks_anew * looks_anew)
            Scout();
    }
    if (now >= m_next_fright)
    {
        m_next_fright = now + between_frights;
        Frighten();
    }
    if (!m_looks.empty())
    {
        const Look look = m_looks.back();
        m_looks.pop_back();
        LookInto(look);
    }
    const bool is_shy = std::ranges::any_of(m_flocks, [&](const Flock& flock) { return kind_of(flock).is_shy(); });
    m_wake = !m_looks.empty() ? now : is_shy ? std::min(m_next_fright, m_next_second) : m_next_second;
}

bool SmallAnimals::Weigh()
{
    const bool on = DaAi::feature(DaAi::Feature::social);
    const float hour = float(Level().GetGameDayTimeMS()) / game_hour;
    const float rain = env::frame().precipitation.rain_mmh;
    const bool storms = env::services().weather.EffectPlays();
    bool changed = false;
    for (Living& one : m_kinds)
    {
        const Animals::Kind& kind = one.kind;
        const bool may = on && kind.hours.holds(hour) && rain <= kind.most_rain && !(storms && kind.sky == Animals::Sky::Open);
        changed |= std::exchange(one.may, may) != may;
    }
    return changed;
}

// Flocks whose time is over are told to leave, and those that have left are forgotten.
void SmallAnimals::Tend()
{
    const ALife::_TIME_ID time = Level().GetGameTime();
    std::erase_if(m_quiets, [&](const Quiet& quiet) { return quiet.until <= time; });
    std::erase_if(m_flocks, [&](const Flock& flock) {
        if (crowd_player().is_playing(flock.effect))
            return false;
        if (flock.disturbed)
            m_quiets.push_back({flock.key, time + minutes_of_game(kind_of(flock).again)});
        return true;
    });
    for (Flock& flock : m_flocks)
    {
        if (flock.leaves)
            continue;
        const CEntityAlive* const body = flock.body == no_body ? nullptr : Level().m_Carrion.find(flock.body);
        const bool has_body = flock.body == no_body || (body && body->Position().distance_to(flock.place) < body_moved);
        if (has_body && m_kinds[flock.kind].may && Device.vCameraPosition.distance_to(flock.place) < kind_of(flock).reach())
            continue;
        flock.leaves = true;
        crowd_player().stop(flock.effect);
    }
}

void SmallAnimals::Gather()
{
    const Carrion& carrion = Level().m_Carrion;
    if (carrion.empty())
        return;
    const ALife::_TIME_ID time = Level().GetGameTime();
    for (u32 i = 0; i < m_kinds.size(); ++i)
    {
        const Living& one = m_kinds[i];
        const Animals::Kind& kind = one.kind;
        if (!one.may || kind.where != Animals::Where::Carrion)
            continue;
        carrion.each([&](const CEntityAlive& body) {
            const Fvector& place = body.Position();
            if (!kind.appears_at(Device.vCameraPosition.distance_to(place)) || !HasRoom(i) ||
                time < body.GetGameDeathTime() + minutes_of_game(kind.carrion_age))
                return;
            Animals::Drawn drawn{one.hash, body.ID()};
            const u32 key = drawn.next();
            if (drawn.share() < kind.chance && !IsTaken(key) && kind.likes(env::frame().UnderSky({place.x, place.y + 1.f, place.z})))
                Begin(i, key, place, body.ID());
        });
    }
}

// The cells about the camera that may be somebody's are put down to be looked at.
void SmallAnimals::Scout()
{
    const Fvector& eye = Device.vCameraPosition;
    m_looked_from = eye;
    m_looks.clear();
    for (u32 i = 0; i < m_kinds.size(); ++i)
    {
        const Animals::Kind& kind = m_kinds[i].kind;
        if (!m_kinds[i].may || kind.where == Animals::Where::Carrion || !HasRoom(i))
            continue;
        const auto number_at = Animals::Cell::number_at;
        for (s32 x = number_at(eye.x - kind.farthest); x <= number_at(eye.x + kind.farthest); ++x)
            for (s32 z = number_at(eye.z - kind.farthest); z <= number_at(eye.z + kind.farthest); ++z)
                m_looks.push_back({i, x, z});
    }
}

void SmallAnimals::LookInto(const Look& look)
{
    const Living& one = m_kinds[look.kind];
    const CLevelGraph* const graph = ai().get_level_graph();
    if (!graph || !one.may || !HasRoom(look.kind))
        return;
    const Fvector& eye = Device.vCameraPosition;
    const Animals::Cell cell{m_level, one.hash, one.kind.hours.round_of(double(Level().GetGameTime()) / game_hour), look.x, look.z};
    Animals::Drawn points = cell.points();
    const u32 first = points.next() % points_in_cell;
    for (u32 i = 0, tried = 0; i < points_in_cell && tried < most_tried; ++i)
    {
        const u32 point = (first + i * between_points) % points_in_cell;
        const float x = (float(point % points_along) + points.share()) / points_along, z = (float(point / points_along) + points.share()) / points_along;
        const Fvector above{(float(look.x) + x) * Animals::Cell::side, eye.y + 2.f, (float(look.z) + z) * Animals::Cell::side};
        const u32 node = graph->valid_vertex_position(above) ? graph->vertex_id(above) : u32(-1);
        if (!graph->valid_vertex_id(node))
            continue;
        const Fvector place = graph->vertex_position(node);
        Animals::Drawn drawn = cell.flock(place.y);
        const u32 key = drawn.next();
        if (drawn.share() >= one.kind.chance || IsTaken(key) || !one.kind.appears_at(eye.distance_to(place)) || !Suits(one.kind, node, place))
            continue;
        // One the player would see come out of nothing waits for the next search.
        ++tried;
        if (!IsHidden(place) || !IsDeserted(place))
            continue;
        return Begin(look.kind, key, place, no_body);
    }
}

bool SmallAnimals::Suits(const Animals::Kind& kind, const u32 node, const Fvector& place) const
{
    if (kind.where == Animals::Where::Nook && ai().level_graph().vertex_high_cover(node) > closed_in)
        return false;
    const env::EnvironmentFrame& around = env::frame();
    const bool under_sky = around.UnderSky({place.x, place.y + 1.f, place.z});
    if (!kind.likes(under_sky))
        return false;
    switch (*kind.where)
    {
    case Animals::Where::WaterEdge:
    {
        const env::WaterMap& water = *around.water.map;
        return water.SurfaceAt(place) == -flt_max && std::abs(water.ShoreDistance(place)) <= 2.f && water.IceAt(place) < 0.5f;
    }
    case Animals::Where::Wood: return under_sky && env::feedback().green >= 0.5f;
    default: return true;
    }
}

bool SmallAnimals::IsHidden(const Fvector& place) const
{
    const Fvector& eye = Device.vCameraPosition;
    Fvector way = Fvector{place.x, place.y + 0.3f, place.z}.sub(eye);
    const float distance = way.magnitude();
    if (distance >= sight || way.dotproduct(Device.vCameraDirection) < distance * 0.5f)
        return true;
    way.mul(1.f / std::max(distance, 0.01f));
    return Level().ObjectSpace.RayTest(eye, way, distance, collide::rqtStatic, nullptr, nullptr);
}

bool SmallAnimals::IsDeserted(const Fvector& place)
{
    Level().ObjectSpace.GetNearest(m_near, place, deserted, nullptr);
    return std::ranges::none_of(m_near, [](IGameObject* const object) {
        const CEntityAlive* const creature = object->cast_entity_alive();
        return creature && creature->g_Alive();
    });
}

void SmallAnimals::Begin(const u32 kind, const u32 key, const Fvector& place, const u16 body)
{
    const Living& one = m_kinds[kind];
    const effects::Handle effect = crowd_player().play(one.effect, {.place = {.position = place}});
    if (!effect)
        return;
    const float count = float(Random.randI(s32(one.kind.fewest), s32(one.kind.greatest) + 1));
    crowd_player().set(effect, "count", {&count, 1});
    m_flocks.push_back({kind, key, effect, crowd_player().emitter_of(effect, "flock"), place, body, false, false});
}

// Those who go by make them wary by day and night: people, mutants, the player.
void SmallAnimals::Frighten()
{
    if (std::ranges::none_of(m_flocks, [this](const Flock& flock) { return kind_of(flock).is_shy(); }))
        return;
    crowd::Service& crowds = g_pGamePersistent->Effects().crowds();
    crowds.want_bodies();
    const auto& bodies = crowds.bodies();
    for (Flock& flock : m_flocks)
    {
        const Animals::Kind& kind = kind_of(flock);
        if (!kind.is_shy())
            continue;
        const effects::Box box = crowd_player().bounds_of(flock.effect);
        for (const auto& body : bodies)
        {
            const float speed = body.velocity.magnitude(), distance = box.distance_to(body.place);
            if (const float radius = kind.wary_within(speed); distance < radius)
                crowd_player().call(flock.effect, flock.emitter, "wary", body.place, radius, 1);
            if (const float radius = kind.runs_within(speed); distance < radius)
                flock.disturbed |= crowd_player().call(flock.effect, flock.emitter, "frightened", body.place, radius, 1) > 0;
        }
    }
}

void SmallAnimals::Hear(const u32 type, const Fvector& place, const float range)
{
    const auto is = [type](const u32 what) { return (type & what) == what; };
    if (m_flocks.empty() || !(is(SOUND_TYPE_WEAPON_SHOOTING) || is(SOUND_TYPE_OBJECT_EXPLODING)))
        return;
    for (Flock& flock : m_flocks)
        if (crowd_player().bounds_of(flock.effect).distance_to(place) < std::min(kind_of(flock).shot_radius, range))
            flock.disturbed |= crowd_player().call(flock.effect, flock.emitter, "frightened", place, 0, 1) > 0;
}

void SmallAnimals::Blast(const Fvector& place)
{
    for (Flock& flock : m_flocks)
        if (const float radius = kind_of(flock).blast_radius; radius > 0)
            flock.disturbed |= crowd_player().call(flock.effect, flock.emitter, "shot", place, radius, 1) > 0;
}

void SmallAnimals::Strike(const std::span<const BulletPiece> pieces)
{
    for (Flock& flock : m_flocks)
        for (const BulletPiece& piece : pieces)
            flock.disturbed |= crowd_player().call_along(flock.effect, flock.emitter, "shot", piece.from, piece.to,
                                   kind_of(flock).hit_radius, 1) != effects::no_slot;
}

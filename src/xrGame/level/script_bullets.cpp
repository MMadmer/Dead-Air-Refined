// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"
#include "level/script_bullets.h"

#include "base/Cartridge.h"
#include "base/ModEvents.h"
#include "base/alife_space.h"
#include "base/ammo_def.h"
#include "base/combat/Ballistics.h"
#include "base/section_defs.h"
#include "level/Level_Bullet_Manager.h"
#include "object/GameObject.h"
#include "object/script_game_object.h"
#include "xrEngine/ObjectRef.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
const ModEvents::Event s_bullet_hit{"bullet_hit"};

constexpr pcstr keys_of_a_round[] = {
    "k_dist", "k_disp", "k_hit", "k_impulse", "buck_shot", "impair", "wm_size", "tracer"};

pcstr name_of(const combat::Outcome outcome)
{
    switch (outcome)
    {
    case combat::Outcome::bounced: return "bounced";
    case combat::Outcome::passed: return "passed";
    default: return "stopped";
    }
}
} // namespace

void ScriptShot::confine()
{
    const ScriptBulletNumbers& most = *g_script_bullets;
    clamp(speed, most.speed_within.x, most.speed_within.y);
    clamp(power, most.power_within.x, most.power_within.y);
    clamp(impulse, most.impulse_within.x, most.impulse_within.y);
    clamp(distance, most.distance_within.x, most.distance_within.y);
    clamp(air_resistance, most.air_resistance_within.x, most.air_resistance_within.y);
    clamp(spread, 0.f, most.spread_most);
    count = std::min(count, most.bullets_most);
}

pcstr ScriptBullets::flaw(const shared_str& ammo)
{
    if (!ammo.size() || !pSettings->section_exist(ammo))
        return "there is no such section";

    const auto missing = [&](const pcstr key) { return !pSettings->line_exist(ammo.c_str(), key); };
    const pcstr piercing = GMLib.GetLibraryVersion() >= GAMEMTL_VERSION_CS ? "k_ap" : "k_pierce";
    if (std::ranges::any_of(keys_of_a_round, missing) || missing(piercing) ||
        pSettings->r_float(ammo, "wm_size") <= 0.f)
        return "the section is not one of ammunition";
    return nullptr;
}

u32 ScriptBullets::fire(ScriptShot shot, const shared_str& by)
{
    shot.confine();
    if (!shot.count)
    {
        const int pellets = def_of<AmmoDef>(shot.ammo).round.param_s.buckShot;
        shot.count = u32(clampr(pellets, 1, int(g_script_bullets->bullets_most)));
    }

    auto shooter = std::ranges::find_if(m_shooters, [&](const Shooter& known) { return known.name == by; });
    if (shooter == m_shooters.end())
        shooter = m_shooters.insert(m_shooters.end(), Shooter{by, Allowance(g_script_bullets->of_one)});

    const float amount = float(shot.count);
    const float now = Device.fTimeGlobal;
    if (!shooter->allowance.covers(amount, now) || !m_all.covers(amount, now))
        return 0;
    shooter->allowance.spend(amount);
    m_all.spend(amount);

    if (!++m_last)
        ++m_last;
    m_waiting.push_back({std::move(shot), m_last});
    return m_last;
}

void ScriptBullets::release(CBulletManager& bullets)
{
    m_told = 0;
    for (const auto& [shot, number] : m_waiting)
    {
        // Who answers for the shot has gone since.
        if (!g_objects.holds(shot.owner))
            continue;

        CCartridge round = def_of<AmmoDef>(shot.ammo).round;
        if (shot.tracer)
            round.m_flags.set(CCartridge::cfTracer, *shot.tracer);

        m_random.seed(u64(number));
        const Fvector ahead = Fvector().normalize(shot.ahead);
        const float spread = deg2rad(clampr(shot.spread * round.param_s.kDisp, 0.f, g_script_bullets->spread_most));
        const SVolley volley{
            .position = shot.from,
            .cartridge = round,
            .speed = shot.speed,
            .power = shot.power,
            .impulse = shot.impulse,
            .max_dist = shot.distance,
            .parent_id = shot.owner.id,
            .weapon_id = shot.weapon != ObjectHandle::no_id ? shot.weapon : shot.owner.id,
            .air_resistance = shot.air_resistance,
            .script = number,
        };
        bullets.AddBullets(volley, shot.count, [&](u32) { return combat::scatter(ahead, spread, m_random); });
    }
    m_waiting.clear();
}

void ScriptBullets::struck(const u32 number, const u16 object, const int part, const Fvector& place,
    const Fvector& direction, const float power, const u16 material, const combat::Outcome outcome)
{
    if (!s_bullet_hit.heard() || m_told == g_script_bullets->told_a_frame)
        return;
    ++m_told;
    ModEvents::Later(
        [number, whom = g_objects.expected(object), part, place, direction, power, material, outcome] {
            const SGameMtl* const surface = GMLib.GetMaterialByIdx(material);
            s_bullet_hit.tell(number, CGameObject::lua_game_object(g_objects.find(whom)), place, direction, power,
                whom ? part : -1, surface ? surface->m_Name.c_str() : nullptr, name_of(outcome));
        });
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/parts/artefact_parts.h"

#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "object/entity_alive.h"
#include "xrPhysics/PhysicsContact.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/Entity.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace Parts
{
namespace
{
// configs\engine\restless_artefacts.ltx
struct RollingData
{
    u32 every;
    Fvector2 push;
    float rests, way;

    void Read(const Tuning::Section& in)
    {
        in(every, "every");
        in(push, "push");
        in(rests, "rests");
        in(way, "way");
    }
};
const Tuning::Table<RollingData> g_rolling{"engine_restless_rolling"};

struct LevitationData
{
    float lifts;

    void Read(const Tuning::Section& in) { in(lifts, "lifts"); }
};
const Tuning::Table<LevitationData> g_levitation{"engine_restless_levitation"};

struct DischargeData
{
    float threshold;
    shared_str glow;
    float glow_size;

    void Read(const Tuning::Section& in)
    {
        in(threshold, "threshold");
        in(glow, "glow");
        in(glow_size, "glow_size");
    }
};
const Tuning::Table<DischargeData> g_discharge{"engine_restless_discharge"};

struct LeapingData
{
    float threshold, radius, push, energy_most, energy_loss;
    u32 looks_again;
    Fvector2 higher;
    float flashes;

    void Read(const Tuning::Section& in)
    {
        in(threshold, "threshold");
        in(radius, "radius");
        in(push, "push");
        in(energy_most, "energy_most");
        in(energy_loss, "energy_loss");
        in(looks_again, "looks_again");
        in(higher, "higher");
        in(flashes, "flashes", EPS_L);
    }
};
const Tuning::Table<LeapingData> g_leaping{"engine_restless_leaping"};

void play_once(const shared_str& effect, const CGameObject& place)
{
    if (!effect.size())
        return;
    CParticlesObject* const particles = CParticlesObject::Create(effect.c_str(), TRUE);
    particles->UpdateParent(place.XFORM(), zero_vel);
    particles->Play(false);
}
} // namespace

void Rolling::load(const pcstr section)
{
    m_period = pSettings->read_if_exists<u32>(section, "time_to_update", g_rolling->every);
    m_impulse_min = pSettings->read_if_exists<float>(section, "impulse_min", g_rolling->push.x);
    m_impulse_max = pSettings->read_if_exists<float>(section, "impulse_max", g_rolling->push.y);
}

void Rolling::frame()
{
    CPhysicsShell* const shell = body();
    if (!shell || Device.dwTimeGlobal - m_last <= m_period)
        return;
    m_last = Device.dwTimeGlobal;
    if (::Random.randF(0.f, 1.f) <= g_rolling->rests)
        return;
    const float way = g_rolling->way;
    const Fvector direction{::Random.randF(-way, way), 0.f, ::Random.randF(-way, way)};
    shell->applyImpulse(direction, ::Random.randF(m_impulse_min, m_impulse_max) * Device.fTimeDelta * shell->getMass());
}

void Levitation::load(const pcstr section)
{
    m_height = pSettings->read_if_exists<float>(section, "jump_height", 0.f);
}

void Levitation::frame()
{
    CPhysicsShell* const shell = m_height > 0 ? body() : nullptr;
    if (!shell)
        return;
    collide::rq_result under;
    if (Level().ObjectSpace.RayPick(object().Position(), {0.f, -1.f, 0.f}, m_height, collide::rqtBoth, under, &object()))
        shell->applyImpulse({0.f, 1.f, 0.f}, g_levitation->lifts * Device.fTimeDelta * shell->getMass());
}

Discharge::~Discharge() { CParticlesObject::Destroy(m_glow); }

void Discharge::load(const pcstr section)
{
    m_threshold = pSettings->read_if_exists<float>(section, "impulse_threshold", g_discharge->threshold);
    m_effect = pSettings->read_if_exists<pcstr>(section, "particle", nullptr);
    m_glow_name = pSettings->read_if_exists<pcstr>(section, "spawn_particle", g_discharge->glow.c_str());
}

void Discharge::spawned()
{
    if (!m_glow_name.size() || object().H_Parent())
        return;
    Fmatrix place;
    const float size = g_discharge->glow_size;
    place.scale(size, size, size);
    place.translate_over(object().Position());
    m_glow = CParticlesObject::Create(m_glow_name.c_str(), FALSE);
    m_glow->UpdateParent(place, zero_vel);
    m_glow->Play(false);
}

void Discharge::leaving() { CParticlesObject::Destroy(m_glow); }

void Discharge::frame()
{
    if (m_glow && object().H_Parent())
        CParticlesObject::Destroy(m_glow);
}

void Discharge::hit(SHit& hit)
{
    if (hit.impulse <= m_threshold)
        return;
    hit.impulse = 0; // a shot does not turn its flight
    // A volley of shot is one answer.
    if (body() && std::exchange(m_last_frame, Device.dwFrame) != Device.dwFrame)
        play_once(m_effect, object());
}

void Leaping::load(const pcstr section)
{
    m_threshold = pSettings->read_if_exists<float>(section, "impulse_threshold", g_leaping->threshold);
    m_radius = pSettings->read_if_exists<float>(section, "radius", g_leaping->radius);
    m_impulse = pSettings->read_if_exists<float>(section, "strike_impulse", g_leaping->push);
    m_energy_max = pSettings->read_if_exists<float>(section, "energy_max", g_leaping->energy_most);
    m_energy_loss = pSettings->read_if_exists<float>(section, "energy_decrease_speed", g_leaping->energy_loss);
    m_effect = pSettings->read_if_exists<pcstr>(section, "particle", nullptr);
}

void Leaping::look_around()
{
    m_near.clear();
    Level().ObjectSpace.GetNearest(m_near, object().Position(), m_radius, &object());
    std::erase_if(m_near, [](IGameObject* const one) {
        const CEntityAlive* const alive = one->getDestroy() ? nullptr : one->cast_entity_alive();
        return !alive || !alive->g_Alive();
    });
}

void Leaping::choose_victim()
{
    if (Device.dwTimeGlobal < m_next_look)
        return;
    look_around();
    if (m_near.empty())
    {
        m_next_look = Device.dwTimeGlobal + g_leaping->looks_again;
        return;
    }
    if (m_near.size() > 1)
        std::erase_if(m_near, [this](IGameObject* const one) { return m_touched == one->cast_entity_alive(); });
    m_victim = ::Random.pick(m_near)->cast_entity_alive();
}

void Leaping::frame()
{
    if (m_energy > 0)
        m_energy -= m_energy_loss * Device.fTimeDelta;

    CPhysicsShell* const shell = body();
    if (!shell)
        return;

    if (m_charged && m_energy > m_impulse && !m_victim)
        choose_victim();

    if (CEntityAlive* const victim = m_victim; victim && victim->g_Alive() && m_energy > m_impulse)
    {
        m_energy -= m_impulse;
        Fvector direction;
        victim->Center(direction);
        direction.sub(object().Position());
        direction.y += ::Random.randF(g_leaping->higher.x, g_leaping->higher.y);
        shell->applyImpulse(direction, m_impulse * Device.fTimeDelta * shell->getMass());
    }
    else if (victim || m_energy <= m_impulse)
    {
        m_victim = nullptr;
        m_charged = false;
    }

    if (m_energy > 0 && ::Random.randF(0.f, 1.f) < m_energy / (m_impulse * g_leaping->flashes))
        play_once(m_effect, object());
}

void Leaping::hit(SHit& hit)
{
    if (hit.impulse <= m_threshold)
        return;
    look_around();
    if (m_near.empty())
        return;
    m_charged = true;
    m_victim = nullptr;
    m_touched = nullptr;
    m_energy = std::min(m_energy + m_impulse * hit.impulse, m_energy_max);
    hit.impulse = 0; // a shot does not turn its flight
}

void Leaping::body_made(CPhysicsShell& body)
{
    body.set_ContactCallback(nullptr); // its leaps leave no marks and make no sound
    body.add_ContactEvent(on_contact);
}

void Leaping::on_contact(const SPHContactEvent& contact)
{
    if (!contact.other.shape)
        return;
    const CGameObject* const own = smart_cast<CGameObject*>(contact.own.holder);
    Leaping* const leaping = own ? own->part<Leaping>() : nullptr;
    if (!leaping || !leaping->m_victim)
        return;
    if (CEntityAlive* const reached = smart_cast<CEntityAlive*>(contact.other.holder); reached && reached->g_Alive())
    {
        leaping->m_victim = nullptr;
        leaping->m_touched = reached;
        leaping->m_charged = true;
    }
}
} // namespace Parts

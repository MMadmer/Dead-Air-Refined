// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/veil.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/detail_path_manager.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/CustomMonster.h"
#include "object/damage_manager.h"
#include "base/detail_path_manager_space.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "object/ParticlesPlayer.h"
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"

namespace
{
struct InvisibilityRules
{
    u32 shortest_state;
    float seen_within, veiled_within;
    void Read(const Tuning::Section& in)
    {
        in(shortest_state, "shortest_state");
        in(seen_within, "seen_within");
        in(veiled_within, "veiled_within");
    }
};
const Tuning::Table<InvisibilityRules> g_invisibility{"engine_invisibility"};

constexpr u32 sound_of_change = MonsterSound::eMonsterSoundCustom | 6;
}

void Veil::load(pcstr section)
{
    body.movement().detail().add_velocity(MonsterMovement::eVelocityParameterInvisible,
        CDetailPathManager::STravelParams(pSettings->r_float(section, "Velocity_Invisible_Linear"),
            pSettings->r_float(section, "Velocity_Invisible_Angular")));

    m_veiled_look = pSettings->r_string(section, "Predator_Visual");
    m_particles = pSettings->r_string(section, "Particle_Invisible");

    m_shortest_state =
        pSettings->read_if_exists<u32>(section, "visibility_state_change_min_delay", g_invisibility->shortest_state);
    m_seen_radius = pSettings->read_if_exists<float>(section, "full_visibility_radius", g_invisibility->seen_within);
    m_veiled_radius =
        pSettings->read_if_exists<float>(section, "partial_visibility_radius", g_invisibility->veiled_within);
}

void Veil::reload()
{
    add_sound("Sound_Invisibility_Change_State", g_monster_voice->invisibility,
        MonsterSound::eChannelIndependent << 1, sound_of_change);
}

void Veil::reinit()
{
    m_forced = State::Unset;
    m_own_look = body.cNameVisual();
    m_order = Order::None;
    m_worn = false;

    if (body.g_Alive())
        hide();
}

void Veil::begin_frame()
{
    const CEntityAlive* const enemy = body.g_Alive() ? body.EnemyMan.get_enemy() : nullptr;
    if (!enemy)
    {
        set(State::Seen);
        return;
    }

    const float distance = enemy->Position().distance_to(body.Position());
    if (distance <= body.override_if_debug("full_visibility_radius", m_seen_radius))
        set(State::Seen);
    else if (distance <= body.override_if_debug("partial_visibility_radius", m_veiled_radius))
        set(State::Veiled);
    else
        set(State::Unseen);
}

void Veil::update()
{
    if (body.g_Alive())
        return;
    body.setVisible(TRUE);
    if (body.state_invisible)
        show();
}

void Veil::on_death() { show(); }

bool Veil::may_start(ControlCom::EControlType move)
{
    return move != ControlCom::eControlRunAttack || !body.state_invisible;
}

void Veil::set(State state)
{
    if (m_forced != State::Unset)
        state = m_forced;
    if (state == State::Unset || state == m_state)
        return;

    const u32 shortest = body.override_if_debug("visibility_state_change_min_delay", m_shortest_state);
    if (Device.dwTimeGlobal < m_changed_at + shortest)
        return;

    m_changed_at = Device.dwTimeGlobal;
    m_state = state;

    switch (state)
    {
    case State::Seen: show(); break;
    case State::Veiled: hide(); break;
    default: body.sound().play(sound_of_change); break;
    }
}

void Veil::force(State state)
{
    m_forced = state;
    set(state);
}

void Veil::order_to_hide()
{
    m_order = Order::Hide;
    put_on();
}

void Veil::order_to_show()
{
    m_order = Order::Show;
    take_off();
}

void Veil::vanish(bool gone)
{
    body.state_invisible = gone;
    body.setVisible(!gone);
}

void Veil::hide()
{
    body.state_invisible = true;
    put_on();
}

void Veil::show()
{
    body.state_invisible = false;
    take_off();
}

void Veil::put_on()
{
    if (m_order == Order::Show || (m_order == Order::None && m_worn))
        return;

    body.cNameVisual_set(m_veiled_look);
    changed();
    m_worn = true;
}

void Veil::take_off()
{
    if (m_order == Order::Hide || (m_order == Order::None && !m_worn))
        return;

    body.cNameVisual_set(m_own_look);
    changed();
    m_worn = false;
}

void Veil::changed()
{
    body.CDamageManager::reload(body.cNameSect().c_str(), "damage", pSettings);
    body.CParticlesPlayer::StartParticles(m_particles, Fvector().set(0.f, 0.1f, 0.f), body.ID());
    body.sound().play(sound_of_change);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/parts/unseen.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/creature_kind.h"
#include "ai/monsters/monster_velocity_space.h"
#include "Actor.h"
#include "actor_memory.h"
#include "carried_sounds.h"
#include "detail_path_manager.h"
#include "drives/hover_drive.h"
#include "Hit.h"
#include "Include/xrRender/Kinematics.h"
#include "ParticlesObject.h"
#include "visual_memory_manager.h"
#include "xrPhysics/PhysicsShell.h"
#include "ai/monsters/creature_traits.h"
#include "CustomMonster.h"
#include "detail_path_manager_space.h"
#include "Entity.h"
#include "GameObject.h"
#include "movement_manager.h"
#include "PhysicsShellHolder.h"
#include "vision_client.h"
#include "xrServerEntities/xrServer_Object_Base.h"

void Unseen::load(pcstr section)
{
    body.movement().detail().add_velocity(MonsterMovement::eVelocityParameterInvisible,
        CDetailPathManager::STravelParams(pSettings->r_float(section, "Velocity_Invisible_Linear"),
            pSettings->r_float(section, "Velocity_Invisible_Angular")));

    m_haze = pSettings->read_if_exists<pcstr>(section, "Particles_Hidden", nullptr);
    m_sparks = pSettings->read_if_exists<pcstr>(section, "Particles_Idle", nullptr);
    m_wound = pSettings->read_if_exists<pcstr>(section, "Particles_Damage", nullptr);
    m_end = pSettings->read_if_exists<pcstr>(section, "Particles_Death", nullptr);
    if (const pcstr voice = pSettings->read_if_exists<pcstr>(section, "Sound_Idle", nullptr))
        m_voice.create(voice, st_Effect, SOUND_TYPE_MONSTER_TALKING);

    m_hover = body.drive_of<HoverDrive>();
}

void Unseen::reinit()
{
    body.state_invisible = true;
    body.setVisible(false);
}

void Unseen::on_spawn(const CSE_Abstract& /*server*/)
{
    const bool alive = body.g_Alive();
    body.setVisible(!alive && !body.kind().traits.unseen_corpse);
    if (!alive)
        return;

    const auto hang = [this](const shared_str& particles) -> CParticlesObject* {
        if (particles.empty())
            return nullptr;
        return body.PlayParticles(particles, body.Position(), Fvector().set(0.f, 0.1f, 0.f), false);
    };
    m_haze_now = hang(m_haze);
    m_sparks_now = hang(m_sparks);
}

void Unseen::on_destroy() { clear(); }

void Unseen::clear()
{
    for (CParticlesObject** const particles : {&m_haze_now, &m_sparks_now})
    {
        if (*particles)
            CParticlesObject::Destroy(*particles);
    }
}

void Unseen::update()
{
    if (body.g_Alive() && m_voice._handle() && !m_voice._feedback())
    {
        m_voice.play_at_pos(&body, body.Position());
        carry_sound(m_voice, body);
    }
}

void Unseen::update_frame()
{
    static constexpr float near_the_player = 85.f; // m

    for (CParticlesObject* const particles : {m_haze_now, m_sparks_now})
    {
        if (particles)
            particles->SetXFORM(body.XFORM());
    }

    // No picture of it keeps it in every frame, so facing it does.
    CActor* const actor = Actor();
    if (actor && actor->memory().visual().visible_now(&body) &&
        actor->Position().distance_to(body.Position()) < near_the_player)
    {
        body.MakeMeCrow();
    }
}

void Unseen::begin_hit(const SHit& hit)
{
    const bool again = std::exchange(m_wounded_frame, Device.dwFrame) == Device.dwFrame;
    if (again || !body.g_Alive() || hit.hit_type != ALife::eHitTypeFireWound || hit.bone() == BI_NONE ||
        m_wound.empty())
    {
        return;
    }

    Fvector wound = hit.bone_space_position();
    smart_cast<IKinematics*>(body.Visual())->LL_GetBoneInstance(hit.bone()).mTransform.transform_tiny(wound);
    body.XFORM().transform_tiny(wound);
    body.PlayParticles(m_wound, wound, Fvector().set(0.f, 1.f, 0.f));
}

void Unseen::begin_death()
{
    if (body.kind().traits.unseen_corpse)
        return;

    body.setVisible(true);
    if (CPhysicsShell* const shell = body.PPhysicsShell())
    {
        Fmatrix lying = body.XFORM();
        lying.translate_over(ground());
        shell->SetTransform(lying);
    }
    else
        body.Position() = ground();
}

void Unseen::on_death()
{
    if (!m_end.empty())
    {
        Fvector end = ground();
        end.y += m_hover ? m_hover->height_ahead() : 0.f;
        body.PlayParticles(m_end, end, Fvector().set(0.f, 1.f, 0.f), true, false);
    }
    clear();
}

Fvector Unseen::ground() const
{
    return m_hover && &body.drive() == m_hover ? m_hover->ground() : body.Position();
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/unseen.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "object/carried_sounds.h"
#include "creature/detail_path_manager.h"
#include "creature/drives/hover_drive.h"
#include "base/Hit.h"
#include "Include/xrRender/Kinematics.h"
#include "object/ParticlesObject.h"
#include "object/visual_memory_manager.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/CustomMonster.h"
#include "base/detail_path_manager_space.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "object/PhysicsShellHolder.h"
#include "level/vision_client.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
struct UnseenRules
{
    float in_every_frame_within;
    void Read(const Tuning::Section& in)
    {
        in(in_every_frame_within, "in_every_frame_within");
    }
};
const Tuning::Table<UnseenRules> g_unseen{"engine_invisibility_unseen"};
} // namespace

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
    for (CParticlesObject* const particles : {m_haze_now, m_sparks_now})
    {
        if (particles)
            particles->SetXFORM(body.XFORM());
    }

    // No picture of it keeps it in every frame, so facing it does.
    CActor* const actor = Actor();
    if (actor && actor->memory().visual().visible_now(&body) &&
        actor->Position().distance_to(body.Position()) < g_unseen->in_every_frame_within)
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

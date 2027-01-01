// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "item/artefact_activation.h"

#include "item/Artefact.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "object/carried_sounds.h"
#include "base/restriction_space.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/ParticlesPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "base/ShapeData.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/xrServer_Space.h"
#include "xrCore/Tuning.h"

namespace
{
struct ArtefactRise
{
    float rises_to; // metres over the ground
    float lift; // of its weight

    void Read(const Tuning::Section& in)
    {
        in(rises_to, "rises_to", 0.01f);
        in(lift, "lift");
    }
};
const Tuning::Table<ArtefactRise> g_artefact_rise{"engine_artefact_activation"};
} // namespace

ArtefactActivation::ArtefactActivation(CArtefact& artefact, const ArtefactDef& def, const u16 owner)
    : m_artefact(artefact), m_def(def), m_owner(owner)
{
    m_light.create(IRender_Light::POINT).set_shadow(true);
    m_light.follow(artefact, false);
    m_light.set(true);

    // It needs every frame until it is over, however far the eye is.
    m_artefact.processing_activate();
    Level().Post({GE_OWNERSHIP_REJECT, owner, GameEvent::Release{artefact.ID()}});
    begin_stage(ArtefactDef::Starting);
}

void ArtefactActivation::begin_stage(const u32 stage)
{
    m_stage = stage;
    m_since = Device.fTimeGlobal;
    const ArtefactDef::Stage& now = m_def.stages[stage];

    if (stage == ArtefactDef::Flying)
        CPHUpdateObject::Activate();
    else
        CPHUpdateObject::Deactivate();

    m_sound.stop();
    if (now.sound.size())
    {
        m_sound.create(now.sound.c_str(), st_Effect, sg_SourceType);
        m_sound.play_at_pos(&m_artefact, m_artefact.Position());
        carry_sound(m_sound, m_artefact);
    }

    m_light.set_range(now.range);
    m_light.set_color(now.color);

    if (now.particles.size())
    {
        m_artefact.CParticlesPlayer::StartParticles(
            now.particles, Fvector{0.f, 1.f, 0.f}, m_artefact.ID(), iFloor(now.time * 1000.f));
    }
    if (now.motion.size())
    {
        if (IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(m_artefact.Visual()))
            model->PlayCycle(now.motion.c_str());
    }

    if (stage == ArtefactDef::Spawning)
        spawn_anomaly();
}

void ArtefactActivation::end()
{
    m_stage = ArtefactDef::StageCount;
    m_sound.stop();
    m_light.destroy();
    m_artefact.processing_deactivate();
    m_artefact.DestroyObject();
}

void ArtefactActivation::frame()
{
    if (m_stage == ArtefactDef::StageCount || Device.fTimeGlobal - m_since < m_def.stages[m_stage].time)
        return;
    if (m_stage + 1 < ArtefactDef::StageCount)
        begin_stage(m_stage + 1);
    else
        end();
}

void ArtefactActivation::PhDataUpdate(float)
{
    CPhysicsShell* const body = m_artefact.PPhysicsShell();
    if (body && Level().ObjectSpace.RayTest(
        m_artefact.Position(), Fvector{0.f, -1.f, 0.f}, g_artefact_rise->rises_to, collide::rqtBoth, nullptr, &m_artefact))
    {
        body->applyGravityAccel(Fvector{0.f, physics_world()->Gravity() * g_artefact_rise->lift, 0.f});
    }
}

void ArtefactActivation::spawn_anomaly() const
{
    Fvector place;
    m_artefact.Center(place);
    CSE_Abstract* object =
        Level().spawn_item(m_def.anomaly.section.c_str(), place, m_artefact.ai_location().level_vertex_id(), 0xffff, true);
    CSE_ALifeAnomalousZone* const zone = smart_cast<CSE_ALifeAnomalousZone*>(object);
    R_ASSERT3(zone, "[artefact_spawn_zones] names a section that is no anomaly", m_def.anomaly.section.c_str());

    CShapeData::shape_def ball;
    ball.type = CShapeData::cfSphere;
    ball.data.sphere.P.set(0.f, 0.f, 0.f);
    ball.data.sphere.R = m_def.anomaly.radius;
    zone->assign_shapes(&ball, 1);
    zone->m_maxPower = m_def.anomaly.power;
    zone->m_owner_id = m_owner;
    zone->m_space_restrictor_type = RestrictionSpace::eRestrictorTypeNone;

    NET_Packet packet;
    object->Spawn_Write(packet, TRUE);
    Level().Send(packet);
    F_entity_Destroy(object);
    Msg("artefact [%s] spawned a zone [%s] at [%f]", m_artefact.cName().c_str(), m_def.anomaly.section.c_str(),
        Device.fTimeGlobal);
}

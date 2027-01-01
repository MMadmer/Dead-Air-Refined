// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/parts/hiding_part.h"

#include "item/Artefact.h"
#include "Include/xrRender/Kinematics.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrPhysics/PhysicsShell.h"
#include "base/artefact_def.h"
#include "object/GameObject.h"
#include "object/ParticlesPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "base/section_defs.h"
#include "xrCore/Tuning.h"

namespace Parts
{
namespace
{
struct HidingRules
{
    u32 seen_time, unseen_time; // ms
    int give_away_time; // ms
    float give_away_distance; // m, to the eye at least
    float aim_reach; // m
    float push_period; // s
    float hop_speed; // m/s: a slower one has come to rest
    float strays_by; // degrees off its way
    float hop_up; // of the hop along its way

    void Read(const Tuning::Section& in)
    {
        in(seen_time, "seen_time");
        in(unseen_time, "unseen_time");
        in(give_away_time, "give_away_time");
        in(give_away_distance, "give_away_distance");
        in(aim_reach, "aim_reach");
        in(push_period, "push_period");
        in(hop_speed, "hop_speed");
        in(strays_by, "strays_by");
        in(hop_up, "hop_up");
    }
};
const Tuning::Table<HidingRules> g_hiding{"engine_artefact_hiding"};
} // namespace

CArtefact& Hiding::artefact() const { return static_cast<CArtefact&>(object()); }

void Hiding::load(const pcstr section) { m_def = &def_of<ArtefactDef>(section); }

void Hiding::give_away(const int ms)
{
    const ArtefactDef::Sign& sign = m_def->sign;
    if (!sign.particles.size())
        return;

    CArtefact& self = artefact();
    IKinematics* const model = smart_cast<IKinematics*>(self.Visual());
    const u16 bone = model && sign.bone.size() ? model->LL_BoneID(sign.bone) : BI_NONE;
    R_ASSERT3(bone != BI_NONE, "The model of an artefact that hides lacks its 'particles_bone'", self.cNameSect().c_str());
    self.CParticlesPlayer::StartParticles(sign.particles, bone, Fvector{0.f, 1.f, 0.f}, self.ID(), ms, true);
}

void Hiding::show(const bool seen)
{
    m_changed = Device.dwTimeGlobal;
    CArtefact& self = artefact();
    if (seen == !!self.getVisible())
        return;

    self.SetAura(seen);
    self.setVisible(seen);
    if (!seen)
        return;

    give_away();
    if (m_def->sign.sound.size())
    {
        m_sound.create(m_def->sign.sound.c_str(), st_Effect, sg_SourceType);
        m_sound.play_at_pos(nullptr, self.Position());
    }
}

void Hiding::think(u32)
{
    const CArtefact& self = artefact();
    if (self.H_Parent() || self.IsActivated())
        return;

    const u32 since = Device.dwTimeGlobal - m_changed;
    if (self.getVisible())
    {
        if (m_def->rank && since > g_hiding->seen_time)
            show(false);
    }
    else if (since > g_hiding->unseen_time)
    {
        m_changed = Device.dwTimeGlobal;
        if (self.Position().distance_to(Device.vCameraPosition) > g_hiding->give_away_distance)
            give_away(g_hiding->give_away_time);
    }
}

void Hiding::follow(const pcstr path, const u32 from, const Fvector& push)
{
    const CPatrolPath* const found = ai().patrol_paths().path(path, true);
    if (!found || !found->vertex(from))
        return;
    m_path = found;
    m_aim = from;
    m_push = push;
    CPHUpdateObject::Activate();
}

void Hiding::stray()
{
    m_path = nullptr;
    CPHUpdateObject::Deactivate();
}

void Hiding::PhDataUpdate(const float step)
{
    m_since_push += step;
    if (m_since_push < g_hiding->push_period)
        return;
    m_since_push = 0;

    CArtefact& self = artefact();
    CPhysicsShell* const body = self.PPhysicsShell();
    if (!body || !body->isActive() || self.getVisible())
        return;

    const Fvector& place = self.Position();
    if (place.distance_to(m_path->vertex(m_aim)->data().position()) < g_hiding->aim_reach)
    {
        CPatrolPath::const_iterator way, end;
        m_path->begin(m_aim, way, end);
        if (way != end)
            m_aim = (way + ::Random.randI(s32(end - way)))->vertex_id();
    }

    Fvector direction;
    direction.sub(m_path->vertex(m_aim)->data().position(), place).normalize_safe();
    Fvector velocity;
    self.PHGetLinearVell(velocity);
    if (velocity.square_magnitude() < _sqr(g_hiding->hop_speed) ||
        velocity.dotproduct(direction) < _cos(g_hiding->strays_by * PI / 180.f))
        body->applyGravityAccel(Fvector{direction.x, direction.y + g_hiding->hop_up, direction.z}.mul(m_push));
}
} // namespace Parts

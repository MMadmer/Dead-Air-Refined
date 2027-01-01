#include "StdAfx.h"
#include "item/Artefact.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "item/artefact_activation.h"
#include "object/entity_alive.h"
#include "object/parts/hiding_part.h"
#include "xrEngine/xr_level_controller.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/alife_simulator_base.h"
#include "item/attachable_item.h"
#include "base/game_event.h"
#include "item/inventory_item.h"
#include "object/ParticlesPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "base/section_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrCore/Tuning.h"

namespace
{
struct ArtefactRules
{
    using Turns = std::array<u32, 2>; // milliseconds between two turns, the shortest and the longest

    shared_str motion;
    // Nearer to the eye than this, or held, or on its way to an anomaly, an artefact takes the turns of a thing in use;
    // farther off a few turns in a few seconds are enough.
    float lively_within;
    Turns lively_turns, distant_turns;

    void Read(const Tuning::Section& in)
    {
        in(motion, "motion");
        in(lively_within, "lively_within");
        in(lively_turns, "lively_turns", 1, 60000);
        in(distant_turns, "distant_turns", 1, 60000);
    }
};
const Tuning::Table<ArtefactRules> g_artefact{"engine_artefact"};

// The overrides of the artefacts that are not on the level.
WaitingArtefactOverrides waiting_overrides;

u32 section_checksum(const shared_str& section) { return crc32(section.c_str(), u32(section.size())); }

CArtefact* artefact_on_level(const u16 id)
{
    return g_pGameLevel ? smart_cast<CArtefact*>(Level().Objects.net_Find(id)) : nullptr;
}
} // namespace

CArtefact::CArtefact()
{
    shedule.t_min = g_artefact->lively_turns[0];
    shedule.t_max = g_artefact->lively_turns[1];
}

CArtefact::~CArtefact() = default;

void CArtefact::Load(LPCSTR section)
{
    m_artefact_def = &def_of<ArtefactDef>(section);
    if (m_artefact_def->hides)
        add_part<Parts::Hiding>();

    inherited::Load(section);

    m_powers = m_artefact_def->powers;
    m_immunities = m_artefact_def->immunities;
    m_carry_weight = m_artefact_def->carry_weight;
}

float CArtefact::Value(const ArtefactValue place) const
{
    switch (place)
    {
    case ArtefactValue::Weight: return OwnWeight();
    case ArtefactValue::Health: return m_powers.health;
    case ArtefactValue::Radiation: return m_powers.radiation;
    case ArtefactValue::Satiety: return m_powers.satiety;
    case ArtefactValue::Power: return m_powers.power;
    case ArtefactValue::Bleeding: return m_powers.bleeding;
    case ArtefactValue::CarryWeight: return m_carry_weight;
    default: return m_immunities.GetHitImmunity(artefact_immunities[u32(place) - u32(ArtefactValue::Immunities)]);
    }
}

void CArtefact::Take(const ArtefactValue place, const float value)
{
    R_ASSERT3(std::isfinite(value), "A script gives an artefact what is no number", cNameSect().c_str());
    switch (place)
    {
    case ArtefactValue::Weight: SetWeight(value); break;
    case ArtefactValue::Health: m_powers.health = value; break;
    case ArtefactValue::Radiation: m_powers.radiation = value; break;
    case ArtefactValue::Satiety: m_powers.satiety = value; break;
    case ArtefactValue::Power: m_powers.power = value; break;
    case ArtefactValue::Bleeding: m_powers.bleeding = value; break;
    case ArtefactValue::CarryWeight: m_carry_weight = value; break;
    default:
        m_immunities.SetHitImmunity(artefact_immunities[u32(place) - u32(ArtefactValue::Immunities)], value);
        break;
    }
}

void CArtefact::SetValue(const ArtefactValue place, const float value)
{
    Take(place, value);
    m_overridden |= 1u << u32(place);
}

void CArtefact::SetBirthValue(const ArtefactValue place, const float value)
{
    if (!(m_overridden & 1u << u32(place)))
        Take(place, value);
}

void CArtefact::SetArtefactHitImmunity(const ALife::EHitType hitType, const float value)
{
    const auto known = std::ranges::find(artefact_immunities, hitType);
    if (known != std::end(artefact_immunities))
        SetValue(ArtefactValue(u32(ArtefactValue::Immunities) + u32(known - std::begin(artefact_immunities))), value);
    else
        m_immunities.SetHitImmunity(hitType, value);
}

SArtefactOverrideSaveState CArtefact::Overrides() const
{
    SArtefactOverrideSaveState record;
    record.sectionChecksum = section_checksum(cNameSect());
    record.changedMask = m_overridden;
    for (u32 place = 0; place < artefactOverrideValueCount; ++place)
        record.values[place] = Value(ArtefactValue(place));
    record.objectId = ID();
    return record;
}

xr_vector<SArtefactOverrideSaveState> CArtefact::CollectOverrideSaveState()
{
    xr_vector<SArtefactOverrideSaveState> records;
    if (!ai().get_alife())
        return records;

    u32 next_id = 0;
    while (const CSE_ALifeDynamicObject* const object =
               ai().alife().objects().next_save_extension_object(ESaveExtensionObjectType::Artefact, next_id))
    {
        const u32 checksum = section_checksum(object->s_name);
        const CArtefact* const artefact = artefact_on_level(object->ID);
        if (artefact && artefact->m_overridden && section_checksum(artefact->cNameSect()) == checksum)
        {
            if (const SArtefactOverrideSaveState record = artefact->Overrides(); record.valid())
                records.push_back(record);
        }
        else if (const SArtefactOverrideSaveState* const record = waiting_overrides.find(object->ID, checksum))
            records.push_back(*record);
    }
    return records;
}

void CArtefact::StageOverrideSaveState(const xr_vector<SArtefactOverrideSaveState>& state)
{
    waiting_overrides.stage(state);
}

void CArtefact::ClearOverrideSaveState() { waiting_overrides.clear(); }

void CArtefact::ForgetOverrideSaveState(const CSE_Abstract& serverObject)
{
    waiting_overrides.forget(serverObject.ID);
    // One still on the level goes without leaving a record to whoever gets its id next.
    if (CArtefact* const artefact = artefact_on_level(serverObject.ID))
        artefact->m_overridden = 0;
}

bool CArtefact::net_Spawn(CSE_Abstract* DC)
{
    const bool result = inherited::net_Spawn(DC);
    if (!result || !DC)
        return result;

    m_overridden = 0;
    if (const auto record = waiting_overrides.take(DC->ID, section_checksum(cNameSect())))
    {
        for (u32 place = 0; place < artefactOverrideValueCount; ++place)
        {
            if (record->changedMask & 1u << place)
                SetValue(ArtefactValue(place), record->values[place]);
        }
    }

    SetAura(true);
    if (IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(Visual());
        model && model->ID_Cycle_Safe(g_artefact->motion.c_str()))
    {
        model->PlayCycle(g_artefact->motion.c_str());
    }
    SetState(eHidden);

    return result;
}

void CArtefact::net_Destroy()
{
    if (m_overridden && ai().get_alife())
        waiting_overrides.keep(Overrides());

    inherited::net_Destroy();

    m_light.destroy();
    m_activation.reset();
}

void CArtefact::OnH_A_Chield()
{
    inherited::OnH_A_Chield();

    SetAura(false);
    if (Parts::Hiding* const hiding = part<Parts::Hiding>())
        hiding->stray();
}

void CArtefact::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    SetAura(true);
}

void CArtefact::SetAura(const bool on)
{
    m_light.destroy();
    if (on && m_artefact_def->glow.on)
    {
        m_light.create(IRender_Light::POINT).set_shadow(m_artefact_def->glow.shadow);
        m_light.set_color(m_artefact_def->glow.color);
        m_light.set_range(m_artefact_def->glow.range);
        m_light.follow(*this, false);
        m_light.set(true);
    }

    if (!m_artefact_def->particles.size())
        return;
    if (on)
        CParticlesPlayer::StartParticles(m_artefact_def->particles, Fvector{0.f, 1.f, 0.f}, ID(), -1, false);
    else
        CParticlesPlayer::StopParticles(m_artefact_def->particles, BI_NONE, true);
}

void CArtefact::UpdateCL()
{
    inherited::UpdateCL();

    if (m_activation)
        m_activation->frame();
}

void CArtefact::UpdateParts()
{
    if (m_lively && !m_activation)
        inherited::UpdateParts();
}

void CArtefact::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    Fvector velocity{};
    IGameObject* const holder = H_Parent() ? H_Root() : nullptr;
    if (holder)
    {
        if (CPhysicsShellHolder* const body = holder->cast_physics_shell_holder())
            body->PHGetLinearVell(velocity);
        if (!CAttachableItem::enabled())
            XFORM().set(holder->XFORM());
    }
    CParticlesPlayer::SetParentVel(velocity);

    // What lies in a container sleeps.
    m_lively = m_activation || (holder && !Container());
    if (!m_lively && !holder)
    {
        Fvector center;
        Center(center);
        m_lively = Device.vCameraPosition.distance_to(center) - Radius() < g_artefact->lively_within;
    }
    const ArtefactRules::Turns& turns = m_lively ? g_artefact->lively_turns : g_artefact->distant_turns;
    shedule.t_min = turns[0];
    shedule.t_max = turns[1];
}

void CArtefact::create_physic_shell()
{
    m_pPhysicsShell = P_build_Shell(this, false);
    m_pPhysicsShell->Deactivate();
}

void CArtefact::ActivateArtefact()
{
    const IGameObject* const owner = H_Parent();
    if (!m_activation && owner && m_artefact_def->becomes_anomaly())
        m_activation = xr_make_unique<ArtefactActivation>(*this, *m_artefact_def, owner->ID());
}

bool CArtefact::CanTake() const { return inherited::CanTake() && !m_activation; }

void CArtefact::SwitchVisibility(const bool seen)
{
    if (Parts::Hiding* const hiding = part<Parts::Hiding>())
        hiding->show(seen);
}

void CArtefact::FollowByPath(LPCSTR path_name, int start_idx, Fvector magic_force)
{
    if (Parts::Hiding* const hiding = part<Parts::Hiding>())
        hiding->follow(path_name, u32(start_idx), magic_force);
}

void CArtefact::MoveTo(Fvector const& position)
{
    if (!PPhysicsShell())
        return;

    Fmatrix M = XFORM();
    M.translate(position);
    ForceTransform(M);
}

void CArtefact::ForceTransform(const Fmatrix& m)
{
    VERIFY(PPhysicsShell());
    XFORM().set(m);
    PPhysicsShell()->SetGlTransformDynamic(m);
}

void CArtefact::Hide() { SwitchState(eHiding); }
void CArtefact::Show() { SwitchState(eShowing); }

void CArtefact::UpdateXForm()
{
    if (Device.dwFrame != dwXF_Frame)
    {
        dwXF_Frame = Device.dwFrame;

        if (!H_Parent())
            return;

        // Get access to entity and its visual
        CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());
        if (!E)
            return;

        IKinematics* V = smart_cast<IKinematics*>(E->Visual());
        VERIFY(V);
        if (CAttachableItem::enabled())
            return;

        // Get matrices
        int boneL = -1, boneR = -1, boneR2 = -1;
        E->g_WeaponBones(boneL, boneR, boneR2);
        if (boneR == -1)
            return;

        boneL = boneR2;

        V->CalculateBones();
        Fmatrix& mL = V->LL_GetTransform(u16(boneL));
        Fmatrix& mR = V->LL_GetTransform(u16(boneR));

        // Calculate
        Fmatrix mRes;
        Fvector R, D, N;
        D.sub(mL.c, mR.c);
        D.normalize_safe();
        R.crossproduct(mR.j, D);
        R.normalize_safe();
        N.crossproduct(D, R);
        N.normalize_safe();
        mRes.set(R, N, D, mR.c);
        mRes.mulA_43(E->XFORM());
        XFORM().mul(mRes, offset());
    }
}

bool CArtefact::Action(u16 cmd, u32 flags)
{
    if (cmd == kWPN_FIRE && m_artefact_def->becomes_anomaly())
    {
        if (flags & CMD_START)
        {
            SwitchState(eActivating);
            return true;
        }
        if (flags & CMD_STOP && GetState() == eActivating)
        {
            SwitchState(eIdle);
            return true;
        }
    }
    return inherited::Action(cmd, flags);
}

void CArtefact::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    switch (S)
    {
    case eShowing: PlayHUDMotion("anm_show", "anim_show", FALSE, this, S); break;
    case eHiding:
        if (oldState != eHiding)
            PlayHUDMotion("anm_hide", "anim_hide", true, this, S);
        break;
    case eActivating: PlayHUDMotion("anm_activate", "anim_activate", true, this, S); break;
    case eIdle: PlayAnimIdle(); break;
    }
}

void CArtefact::PlayAnimIdle() { PlayHUDMotion("anm_idle", "anim_idle", true, nullptr, eIdle); }

void CArtefact::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eHiding: SwitchState(eHidden); break;
    case eShowing: SwitchState(eIdle); break;
    case eActivating:
        SwitchState(eHiding);
        Level().Post({GEG_PLAYER_ACTIVATEARTEFACT, H_Parent()->ID(), GameEvent::Object{ID()}});
        break;
    }
}

void CArtefact::OnActiveItem()
{
    SwitchState(eShowing);
    inherited::OnActiveItem();
    SetState(eIdle);
    SetNextState(eIdle);
}

void CArtefact::OnHiddenItem()
{
    SwitchState(eHiding);

    inherited::OnHiddenItem();
    SetState(eHidden);
    SetNextState(eHidden);
}

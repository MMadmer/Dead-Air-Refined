#include "StdAfx.h"
#include "item/CustomDetector.h"
#include "place/ui/ArtefactDetectorUI.h"
#include "player/Actor.h"
#include "Include/xrRender/Kinematics.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "item/Torch.h"
#include "item/Weapon.h"
#include "item/player_hud.h"
#include "item/detector_signal.h"
#include "item/firedeps.h"
#include "object/HudSound.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/ParticlesPlayer.h"
#include "item/HandsDirector.h"
#include "base/section_defs.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>

namespace
{
// configs\engine\detectors.ltx
struct HeldDetectors
{
    std::array<u32, 5> beside;
    u32 motions;
    float worn_out;

    void Read(const Tuning::Section& in)
    {
        in(beside, "beside", KNIFE_SLOT, LAST_SLOT);
        in(motions, "motions");
        in(worn_out, "worn_out");
    }
};
const Tuning::Table<HeldDetectors> g_held_detectors{"engine_held_detectors"};
} // namespace

// The part of the compatibility rule that does not depend on the moment: a one-handed item
// from a slot the detector may share. Reused once the show cycle is over (see OnAnimationEnd).
static bool fits_beside_detector(CHudItem* itm)
{
    if (!itm)
        return true;

    CInventoryItem& iitm = itm->item();
    const u32 slot = iitm.BaseSlot();
    return (slot == ANIMATION_SLOT || std::ranges::contains(g_held_detectors->beside, slot)) && iitm.IsSingleHanded();
}

bool CCustomDetector::CheckCompatibilityInt(CHudItem* itm, u16* slot_to_activate)
{
    if (!itm)
        return true;

    bool bres = fits_beside_detector(itm);
    if (!bres && slot_to_activate)
    {
        *slot_to_activate = NO_ACTIVE_SLOT;
        for (const u32 slot : g_held_detectors->beside)
        {
            const PIItem candidate = m_pInventory->ItemFromSlot(u16(slot));
            if (candidate && candidate->IsSingleHanded())
                *slot_to_activate = u16(slot);
        }

        if (*slot_to_activate != NO_ACTIVE_SLOT)
            bres = true;
    }

    if (itm->GetState() != CHUDState::eShowing)
        bres = bres && !itm->IsPending();

    if (bres)
    {
        CWeapon* W = smart_cast<CWeapon*>(itm);
        if (W)
            bres = bres && (W->GetState() != CHUDState::eBore) && (W->GetState() != CWeapon::eReload) &&
                (W->GetState() != CWeapon::eSwitch);
    }
    return bres;
}

bool CCustomDetector::CheckCompatibility(CHudItem* itm)
{
    if (!inherited::CheckCompatibility(itm))
        return false;

    if (!CheckCompatibilityInt(itm, nullptr))
    {
        HideDetector(true);
        return false;
    }
    return true;
}

void CCustomDetector::HideDetector(bool bFastMode)
{
    if (GetState() != eIdle)
        return;

    // Both modes go through eHiding: fast mode only selects anm_hide_fast, it does not skip
    // the motion. Dropping straight to eHidden and detaching in the same frame made the item
    // vanish from the hand the instant a two-handed weapon was drawn.
    ToggleDetector(bFastMode);
}

void CCustomDetector::ShowDetector(bool bFastMode)
{
    if (GetState() == eHidden)
        ToggleDetector(bFastMode);
}

void CCustomDetector::ToggleDetector(bool bFastMode)
{
    m_bNeedActivation = false;
    m_bFastAnimMode = bFastMode;

    if (GetState() == eHidden)
    {
        // Asked for while the hand is wanted for something else, it comes up afterwards.
        if (g_player_hud->director().left_item_shut())
        {
            m_bNeedActivation = true;
            return;
        }

        PIItem iitem = m_pInventory->ActiveItem();
        CHudItem* itm = (iitem) ? iitem->cast_hud_item() : nullptr;
        u16 slot_to_activate = NO_ACTIVE_SLOT;

        if (CheckCompatibilityInt(itm, &slot_to_activate))
        {
            if (slot_to_activate != NO_ACTIVE_SLOT)
            {
                m_pInventory->Activate(slot_to_activate);
                m_bNeedActivation = true;
            }
            else
            {
                SwitchState(eShowing);
                TurnDetectorInternal(true);
            }
        }
    }
    else if (GetState() == eIdle)
        SwitchState(eHiding);
}

void CCustomDetector::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    ShowHudParticles(S == eIdle);

    switch (S)
    {
    case eShowing:
    {
        // A detector in the hands works, whichever path raised it: a script shows one by its state alone.
        if (!m_bWorking)
            TurnDetectorInternal(true);
        if (!m_detector_def->lamp.lit_once_up)
            SwitchLampOn();
        g_player_hud->attach_item(this);
        m_sounds.PlaySound("sndShow", Fvector().set(0, 0, 0), this, true, false);
        PlayHUDMotion(m_bFastAnimMode ? "anm_show_fast" : "anm_show", "anim_show", FALSE /*TRUE*/, this, GetState());
        SetPending(TRUE);
    }
    break;
    case eHiding:
    {
        if (m_detector_def->lamp.out_on_the_way_down)
            m_light.set(false);
        if (oldState != eHiding)
        {
            m_sounds.PlaySound("sndHide", Fvector().set(0, 0, 0), this, true, false);
            PlayHUDMotion(m_bFastAnimMode ? "anm_hide_fast" : "anm_hide", "anim_hide", TRUE, this, GetState());
            SetPending(TRUE);
        }
    }
    break;
    case eIdle:
    {
        PlayAnimIdle();
        SetPending(FALSE);
    }
    break;
    case eIdleZoom:
    {
        if (m_detector_def->aims)
        {
            if (m_detector_def->lamp.lit_once_up)
                SwitchLampOn();
            PlayHUDMotion("anm_zoom", "anim_idle", TRUE, nullptr, GetState());
            SetPending(FALSE);
        }
        else
        {
            SwitchState(eIdle);
        }
    }
    break;
    }
}

void CCustomDetector::OnAnimationEnd(u32 state)
{
    inherited::OnAnimationEnd(state);
    switch (state)
    {
    case eShowing:
    {
        if (m_detector_def->lamp.lit_once_up)
            SwitchLampOn();
        // A two-handed weapon drawn while this show cycle was still playing found
        // HideDetector in a non-idle state and left both in the hands (the weapon's draw
        // passes allow_activation before the detector is attached). Judge the pair again
        // now, from the state machine itself: GetState() still reads eShowing here, so
        // HideDetector would return early.
        attachable_hud_item* right = g_player_hud->attached_item(0);
        if (right && !fits_beside_detector(right->inventory_item()))
        {
            m_bFastAnimMode = true;
            SwitchState(eHiding);
        }
        else
            SwitchState(eIdle);
        if (IsUsingCondition() && m_detector_def->wear > 0.f)
            ChangeCondition(-m_detector_def->wear);
    }
    break;
    case eHiding:
    {
        SwitchState(eHidden);
        m_light.set(false);
        TurnDetectorInternal(false);
        g_player_hud->detach_item(this);
    }
    break;
    }
}

void CCustomDetector::UpdateXForm() { CInventoryItem::UpdateXForm(); }

CCustomDetector::CCustomDetector(const u8 rank) : m_artefacts(rank) {}

CCustomDetector::~CCustomDetector() { CParticlesObject::Destroy(m_hud_particles); }

bool CCustomDetector::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    IKinematics* visual = smart_cast<IKinematics*>(Visual());
    R_ASSERT(visual);

    if (m_detector_def->lamp.on)
    {
        m_light.create(m_detector_def->lamp.spot ? IRender_Light::SPOT : IRender_Light::POINT, cNameSect_str());
        m_light_bone = visual->LL_BoneID(m_detector_def->lamp.bone);
        m_light.follow(LightFixture::Stand::Of<&CCustomDetector::LampPlace>(this));
        m_light.set(!H_Parent() && !m_detector_def->lamp.in_hands_only);
    }

    if (m_detector_def->world_particles)
    {
        CParticlesPlayer::LoadParticles(visual);
        m_particles_bone = visual->LL_BoneID(m_detector_def->particles_bone);
        if (m_particles_bone == BI_NONE)
            Msg("! Detector '%s' has no particle bone '%s'", cNameSect().c_str(), m_detector_def->particles_bone.c_str());
        StartWorldParticles();
    }

    m_bWorking = false;
    return true;
}

void CCustomDetector::net_Destroy()
{
    CParticlesObject::Destroy(m_hud_particles);
    m_light.destroy();
    inherited::net_Destroy();
}

void CCustomDetector::Load(LPCSTR section)
{
    m_animation_slot = g_held_detectors->motions;
    inherited::Load(section);

    m_detector_def = &def_of<DetectorDef>(section);
    m_artefacts.load(section, "af");

    m_sounds.LoadSound(section, "snd_draw", "sndShow", false, HudSoundUse(sg_SourceType, "draw"));
    m_sounds.LoadSound(section, "snd_holster", "sndHide", false, HudSoundUse(sg_SourceType, "holster"));
    if (pSettings->line_exist(section, "snd_switch"))
        m_sounds.LoadSound(section, "snd_switch", "sndSwitch", false, HudSoundUse(sg_SourceType, "handling"));
}

void CCustomDetector::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    if (!IsWorking())
        return;

    const Fvector& place = H_Parent()->Position();
    Position().set(place);

    const bool worn_out = IsUsingCondition() && GetCondition() <= g_held_detectors->worn_out;
    m_artefacts.look_around(place, worn_out ? 0.f : m_detector_def->reach);
}

bool CCustomDetector::IsWorking() { return m_bWorking && H_Parent() && H_Parent() == Level().CurrentViewEntity(); }

CCustomDetector::NearestArtefact CCustomDetector::ListenForArtefacts()
{
    ArtefactsInReach::Found* nearest = nullptr;
    float nearest_distance = flt_max;
    EachArtefact([&](ArtefactsInReach::Found& found, const float distance)
    {
        if (distance >= nearest_distance)
            return;
        nearest = &found;
        nearest_distance = distance;
    });
    if (!nearest)
        return {};

    NearestArtefact result{nearest->thing, clampr(nearest_distance / m_detector_def->reach, 0.f, 1.f)};
    const Fvector2& periods = nearest->kind->periods;
    const detector::Tone tone = detector::tone_at(periods.x, periods.y, result.share);
    nearest->signal.period = tone.period;
    result.signalled = nearest->signal.due(Device.fTimeDelta);
    if (result.signalled)
    {
        HUD_SOUND_ITEM& sound = nearest->kind->sound;
        HUD_SOUND_ITEM::PlaySound(sound, Fvector{}, this, true);
        if (sound.m_activeSnd)
            sound.m_activeSnd->snd.set_frequency(tone.pitch);
    }
    return result;
}

void CCustomDetector::UpdateVisibility()
{
    const attachable_hud_item* const right = g_player_hud->attached_item(0);
    CHudItem* const beside = right ? right->inventory_item() : nullptr;
    const hands::Director& hands = g_player_hud->director();

    if (!HudItemData())
    {
        if (m_bNeedActivation && !hands.left_item_shut() && CheckCompatibilityInt(beside, nullptr))
            ShowDetector(true);
        return;
    }

    if (hands.left_item_shut())
    {
        LeaveHand(hands.at_once());
        return;
    }

    const CWeapon* const wpn = smart_cast<CWeapon*>(beside);
    if (!wpn)
        return;
    if (wpn->GetState() == CWeapon::eReload || wpn->GetState() == CWeapon::eSwitch)
        LeaveHand(false);
    // Aiming keeps the item in the left hand: one without an aim pose of its own holds its idle
    // while the weapon aims in the right (the shots pay for it, CActor::GetWeaponAccuracy).
    else if (wpn->IsZoomed())
    {
        if (m_detector_def->aims && GetState() != eIdleZoom)
            SwitchState(eIdleZoom);
    }
    else if (GetState() == eIdleZoom)
        SwitchState(eIdle);
}

// The hand is wanted for something else: the item comes back by itself, unless it was on its way down before.
void CCustomDetector::LeaveHand(bool at_once)
{
    const bool returns = m_bNeedActivation || GetState() != eHiding;
    if (at_once)
    {
        SwitchState(eHidden);
        g_player_hud->detach_item(this);
        m_light.set(false);
        TurnDetectorInternal(false);
        StopCurrentAnimWithoutCallback();
    }
    else if (GetState() == eIdleZoom)
        SwitchState(eIdle);
    else
        HideDetector(true);
    m_bNeedActivation = returns;
}

void CCustomDetector::UpdateCL()
{
    inherited::UpdateCL();

    if (H_Parent() && (!IsWorking() || TorchShinesInstead()))
        m_light.set(false);
    MoveHudParticles();

    if (H_Parent() != Level().CurrentEntity())
        return;

    UpdateVisibility();
    if (!IsWorking())
        return;

    DrainCondition(Device.fTimeDelta);
    UpdateAf();
    if (m_ui)
        m_ui->update();
}

void CCustomDetector::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    m_light.set(false);
    // As the torch's: a light the actor holds keeps its shadows whatever the lamps around cost.
    if (m_light.main.render)
        m_light.main.render->set_never_demote(!!smart_cast<CActor*>(H_Parent()));
    if (m_detector_def->world_particles && m_detector_def->particles.size())
        StopParticles(m_detector_def->particles, BI_NONE, true);
}

void CCustomDetector::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    m_artefacts.clear();
    m_light.set(m_detector_def->lamp.on && !m_detector_def->lamp.in_hands_only);
    if (m_light.main.render)
        m_light.main.render->set_never_demote(false);
    StartWorldParticles();
    CParticlesObject::Destroy(m_hud_particles);

    if (GetState() != eHidden)
    {
        // Detaching hud item and animation stop in OnH_A_Independent
        TurnDetectorInternal(false);
        SwitchState(eHidden);
    }
}

void CCustomDetector::OnMoveToRuck(const SInvItemPlace& prev)
{
    inherited::OnMoveToRuck(prev);
    if (prev.type == eItemPlaceSlot)
    {
        SwitchState(eHidden);
        g_player_hud->detach_item(this);
    }
    m_light.set(false);
    TurnDetectorInternal(false);
    StopCurrentAnimWithoutCallback();
}

void CCustomDetector::TurnDetectorInternal(bool b)
{
    m_bWorking = b;
    if (b && !m_ui)
        CreateUI();
}

void CCustomDetector::StartWorldParticles()
{
    if (m_detector_def->world_particles && m_detector_def->particles.size() && m_particles_bone != BI_NONE)
        StartParticles(m_detector_def->particles, m_particles_bone, Fvector{0.f, 1.f, 0.f}, ID(), -1, false);
}

void CCustomDetector::ShowHudParticles(const bool on)
{
    if (!m_detector_def->hud_particles || !m_detector_def->particles.size())
        return;

    if (!on)
        CParticlesObject::Destroy(m_hud_particles);
    else if (!m_hud_particles)
    {
        m_hud_particles = CParticlesObject::Create(m_detector_def->particles.c_str(), FALSE);
        if (m_hud_particles)
            m_hud_particles->Play(true);
    }
}

void CCustomDetector::MoveHudParticles()
{
    attachable_hud_item* const item = m_hud_particles ? HudItemData() : nullptr;
    if (!item)
        return;
    firedeps deps;
    item->setup_firedeps(deps);
    Fmatrix place = deps.m_FireParticlesXForm;
    place.c.set(deps.vLastFP);
    m_hud_particles->UpdateParent(place, Fvector{});
}

void CCustomDetector::SwitchLampOn()
{
    if (!m_detector_def->lamp.on || m_light.burns() || TorchShinesInstead())
        return;
    m_light.set(true);
    if (m_sounds.FindSoundItem("sndSwitch", false))
        m_sounds.PlaySound("sndSwitch", Fvector{}, this, true, false);
}

// In the hands, or at the bone of its model in the world.
Fmatrix CCustomDetector::LampPlace()
{
    if (attachable_hud_item* item = HudItemData())
    {
        firedeps dependencies;
        item->setup_firedeps(dependencies);
        Fmatrix hands = dependencies.m_FireParticlesXForm;
        hands.c = dependencies.vLastFP2;
        return hands;
    }
    IKinematics* visual = smart_cast<IKinematics*>(Visual());
    if (!visual || m_light_bone == BI_NONE)
        return XFORM();
    visual->CalculateBones();
    return Fmatrix().mul_43(XFORM(), visual->LL_GetTransform(m_light_bone));
}

bool CCustomDetector::TorchShinesInstead()
{
    CActor* const actor = m_detector_def->lamp.by_torch ? smart_cast<CActor*>(H_Parent()) : nullptr;
    CTorch* const torch = actor ? smart_cast<CTorch*>(actor->inventory().ItemFromSlot(TORCH_SLOT)) : nullptr;
    return torch && torch->LampOn();
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/PdaInHands.h"

#include "player/Actor.h"
#include "level/GamePersistent.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "item/Torch.h"
#include "player/da_pda3d.h"
#include "player/PdaMotions.h"
#include "item/player_hud.h"
#include "base/section_defs.h"
#include "base/weapon_def.h"
#include "xrCore/Tuning.h"

#include <utility>
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"

namespace
{
// configs\engine\pda_hands.ltx
struct PdaHandsData
{
    u32 missing_motion, bored_after;

    void Read(const Tuning::Section& in)
    {
        in(missing_motion, "missing_motion");
        in(bored_after, "bored_after");
    }
};
const Tuning::Table<PdaHandsData> g_pda_hands{"engine_pda_hands"};
} // namespace

IPlayer* PdaInHands::HoldingActor() const { return &m_holder; }

void PdaInHands::Update()
{
    // Nobody holds it when he is dead, and nobody reads it where he does not see his own hands.
    if (!m_holder.g_Alive() || !m_holder.HUDview())
    {
        if (m_stage != Stage::Away)
        {
            da_pda3d::hide_window();
            GiveBack();
        }
        return;
    }

    const bool wanted = da_pda3d::window_shown();
    if (m_stage == Stage::Away)
    {
        if (!wanted)
            return;
        Ask();
    }
    // An item of the animation slot is raised past the arbiter: it has the hands as long as it plays.
    if (IsShown() && !AreHandsEmpty())
    {
        Drop();
        m_stage = Stage::Waits;
    }
    if (m_stage == Stage::Waits)
    {
        if (!wanted)
            GiveBack();
        else if (m_given && AreHandsEmpty())
            Rise();
        return;
    }

    if (wanted && m_stage == Stage::Goes)
        Rise();
    else if (!wanted && m_stage != Stage::Goes)
        PutDown();
    if (da_pda3d::ui_focused() && da_pda3d::consume_unzoom_request())
        Lower();

    m_clip.move_to(Device.dwTimeGlobal);
    if (m_clip.over())
    {
        m_clip.stop();
        if (m_stage == Stage::Goes)
        {
            GiveBack();
            return;
        }
        m_stage = Stage::Held;
        Rest(false);
    }
    if (m_stage == Stage::Held)
        Hold();
}

void PdaInHands::Forget()
{
    // The windows go before the holder when the level goes.
    if (Level().bReady)
        da_pda3d::hide_window();
    else
        da_pda3d::reset();
    GiveBack();
}

void PdaInHands::hands_taken()
{
    m_given = false;
    if (!IsShown())
        return;
    Drop();
    m_stage = Stage::Waits;
}

void PdaInHands::Ask()
{
    const shared_str& section = da_pda3d::animator_section();
    m_def = &def_of<WeaponDef>(section);
    m_hud_section = pSettings->r_string(section, "hud");
    player_hud::announce_item(m_hud_section);
    if (m_sounds.m_sound_items.empty())
    {
        constexpr struct
        {
            pcstr line;
            pcstr alias;
            u32 noise;
        } sounds[]{
            {"snd_draw", "sndShow", SOUND_TYPE_ITEM_TAKING},
            {"snd_holster", "sndHide", SOUND_TYPE_ITEM_HIDING},
            {"snd_bore", "sndBore", sg_SourceType},
        };
        for (const auto& sound : sounds)
        {
            if (pSettings->line_exist(section, sound.line))
                m_sounds.LoadSound(section.c_str(), sound.line, sound.alias, true, sound.noise);
        }
    }
    constexpr u16 slots = hands::every_slot & ~(1 << ANIMATION_SLOT);
    m_hands.take({.owner = hands::Owner::Pda, .slots = slots, .left_item = true, .guest = this});
    m_stage = Stage::Waits;
}

bool PdaInHands::AreHandsEmpty() const
{
    return m_holder.inventory().GetActiveSlot() == NO_ACTIVE_SLOT && !g_player_hud->attached_item(1);
}

void PdaInHands::Rise()
{
    if (!g_player_hud->attached(*this))
        g_player_hud->attach_item(this);
    Stir();
    m_stage = Stage::Rises;
    m_at_face = false;
    m_headgear.reset();
    m_wants_cursor = false;
    PlayStage("anm_show");
    Sound("sndShow");
    da_pda3d::set_presenter_active(true);
    da_pda3d::on_shown(m_clip.from(), m_clip.till());
}

void PdaInHands::Hold()
{
    if (std::exchange(m_wants_cursor, false))
        Raise(true);
    const bool pushed = da_pda3d::ui_focused() && da_pda3d::joystick_step();
    if (m_clip.running())
        return;
    if (pushed)
        Rest(false);
    AnswerHeadgear();
    if (m_raised || m_holder.AnyMove() || GamePersistent().IsTuningHud() ||
        Device.dwTimeGlobal - m_stirred < g_pda_hands->bored_after)
        return;
    Stir();
    if (PlayFirstOf({"anm_bore"}))
        Sound("sndBore");
}

void PdaInHands::PutDown()
{
    // The hands start by the head.
    const bool from_face = m_raised || m_at_face;
    m_stage = Stage::Goes;
    Lower();
    m_at_face = false;
    PlayStage(from_face && HasMotion("anm_hide_from_aim") ? "anm_hide_from_aim" : "anm_hide");
    Sound("sndHide");
}

void PdaInHands::Drop()
{
    m_stage = Stage::Goes;
    Lower();
    m_at_face = false;
    m_share = 0.f;
    m_clip.stop();
    m_cycle = nullptr;
    if (g_player_hud)
        g_player_hud->detach_item(this);
    da_pda3d::set_presenter_active(false);
}

void PdaInHands::GiveBack()
{
    if (IsShown())
        Drop();
    m_hands.give_back();
    m_given = false;
    m_stage = Stage::Away;
}

bool PdaInHands::Press(EGameActions action)
{
    // Who wants something else in his hands puts the device away: the inventory keeps his word until they are empty.
    u16 slot = NO_ACTIVE_SLOT;
    if (action >= kWPN_1 && action <= kWPN_6)
        slot = u16(action - kWPN_1 + 1);
    else if (action == kWPN_7)
        slot = BINOCULAR_SLOT;
    else if (action == kARTEFACT)
        slot = ARTEFACT_SLOT;
    else if (action == kDETECTOR)
        slot = DETECTOR_SLOT;
    if (slot != NO_ACTIVE_SLOT)
    {
        if (m_stage != Stage::Away && m_holder.inventory().ItemFromSlot(slot))
            da_pda3d::hide_window();
        return false;
    }

    if (!IsShown() || (action != kWPN_FIRE && action != kWPN_ZOOM))
        return false;
    const bool with_cursor = action == kWPN_ZOOM;
    if (m_stage != Stage::Held)
        m_wants_cursor |= with_cursor;
    else if (!m_raised)
        Raise(with_cursor);
    else if (with_cursor)
        da_pda3d::take_cursor();
    return true;
}

// The cursor is let go of on the screen itself: Escape or a key of the PDA (CUIPdaWnd::OnKeyboardAction).
bool PdaInHands::Release(EGameActions action)
{
    if (!IsShown() || (action != kWPN_FIRE && action != kWPN_ZOOM))
        return false;
    if (action == kWPN_FIRE && !da_pda3d::ui_focused())
        Lower();
    return true;
}

void PdaInHands::Stir() { m_stirred = Device.dwTimeGlobal; }

void PdaInHands::Raise(bool with_cursor)
{
    m_raised = true;
    GamePersistent().SetPickableEffectorDOF(true);
    m_holder.SetZoomRndSeed();
    m_holder.StartAimSway(da_pda3d::animator_section());
    Rest(false);
    if (with_cursor)
        da_pda3d::take_cursor();
}

void PdaInHands::Lower()
{
    if (!std::exchange(m_raised, false))
        return;
    GamePersistent().SetPickableEffectorDOF(false);
    m_holder.StopAimSway();
    da_pda3d::give_cursor();
    Stir();
    if (m_stage == Stage::Held)
        Rest(false);
}

void PdaInHands::Rest(bool keep_cycle)
{
    if (m_at_face != m_raised)
    {
        m_at_face = m_raised;
        if (PlayFirstOf({m_raised ? "anm_idle_aim_start" : "anm_idle_aim_end"}))
            return;
    }

    CEntity::SEntityState state{};
    m_holder.g_State(state);
    const pda::Pose pose{
        .raised = m_raised,
        .sprints = state.bSprint != 0,
        .moves = m_holder.AnyMove(),
        .crouches = state.bCrouch != 0,
        .stick = m_raised ? da_pda3d::joystick_suffix() : "",
    };
    string64 name;
    const pcstr idle = pda::idle_of(pose, name, [this](pcstr motion) { return HasMotion(motion); });
    if (!keep_cycle || !m_cycle.size() || xr_strcmp(m_cycle, idle) != 0)
        Play(idle);
}

void PdaInHands::RestHands(bool cut_clip)
{
    if (m_stage == Stage::Held && (cut_clip || !m_clip.running()))
        Rest(false);
}

void PdaInHands::OnMovementChanged(ACTOR_DEFS::EMoveCommand)
{
    if (m_stage != Stage::Held || m_clip.running())
        return;
    Rest(true);
    Stir();
}

// The free hand goes to the headgear when a light or the night vision is switched. The device does not wait for it.
void PdaInHands::AnswerHeadgear()
{
    const CTorch* const torch = smart_cast<CTorch*>(m_holder.inventory().ItemFromSlot(TORCH_SLOT));
    if (!torch)
        return;
    const Headgear now{torch->LampOn(), torch->HeadlampOn(), torch->GetNightVisionStatus()};
    if (std::exchange(m_headgear, now).value_or(now) != now)
        PlayFirstOf({m_raised ? "anm_headlamp_aim" : "anm_headlamp", "anm_headlamp"});
}

bool PdaInHands::HasMotion(pcstr motion) const
{
    const attachable_hud_item* const held = g_player_hud->attached(*this);
    return held && held->has_cycle(motion);
}

u32 PdaInHands::Play(pcstr motion)
{
    m_clip.stop();
    m_cycle = nullptr;
    attachable_hud_item* const held = g_player_hud->attached(*this);
    if (!held)
        return 0;
    const CMotionDef* def = nullptr;
    u8 take = 0;
    const u32 length = held->anim_play(motion, TRUE, def, take);
    if (length)
        m_clip.start(Device.dwTimeGlobal, length);
    else if (def)
        m_cycle = motion;
    return length;
}

// A stage whose motion the hands do not have still ends.
void PdaInHands::PlayStage(pcstr motion)
{
    if (!Play(motion))
        m_clip.start(Device.dwTimeGlobal, g_pda_hands->missing_motion);
}

bool PdaInHands::PlayFirstOf(std::initializer_list<pcstr> clips)
{
    return std::ranges::any_of(clips, [this](pcstr clip) { return HasMotion(clip) && Play(clip); });
}

void PdaInHands::Sound(pcstr alias) { m_sounds.PlaySound(alias, m_holder.Position(), &m_holder, true); }

void PdaInHands::UpdateHudAdditonal(Fmatrix& hands)
{
    const u8 offset = GetCurrentHudOffsetIdx();
    if (!offset)
        return;
    if (const attachable_hud_item* const held = g_player_hud->attached(*this))
        held->offset_hands(offset, m_share, hands);
    m_share = clampr(m_share + (m_raised ? 1.f : -1.f) * Device.fTimeDelta / m_def->zoom_time, 0.f, 1.f);
}

float PdaInHands::HudFov() const
{
    const float whole =
        m_def->hud_fov > 0.f ? m_def->hud_fov / std::max(Device.fFOV, 1.f) : std::max(HandsFovSetting() + m_def->hud_fov_change, 0.f);
    return m_def->framed(whole, m_share);
}

float PdaInHands::Zoom() const { return m_def->bare_ironsight_zoom; }

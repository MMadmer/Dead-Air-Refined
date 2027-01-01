#include "StdAfx.h"
#include "item/HudItem.h"
#include "item/physic_item.h"
#include "base/xrMessages.h"
#include "object/Level.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "xrEngine/CameraBase.h"
#include "item/player_hud.h"
#include "item/hud_marks_def.h"
#include "xrEngine/xr_level_controller.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/Animation/Motion.hpp"

#include "xrUICore/ui_base.h"
#include "xrUICore/Windows/UIWindow.h"
#include "Include/xrRender/UIRender.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "item/attachment_owner.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "object/script_game_object.h"
#include "base/section_defs.h"
#include "xrCore/MotionFlags.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WeatherFrame.h"
#include "base/inventory_space.h"
#include "xrUICore/ui_defs.h"
#include "object/entity_alive.h"

class CUIHudUI final : public CUIWindow
{
    using inherited = CUIWindow;

    attachable_hud_item* m_hud_item{};
    Fmatrix m_transform{ Fidentity };
    shared_str m_attach_bone;
    CUIWindow* m_canvas{};

public:
    CUIHudUI() : inherited("3D HUD UI") {}

    void Load(attachable_hud_item* hud_item, pcstr tag)
    {
        VERIFY(hud_item);
        VERIFY(tag);

        m_hud_item = hud_item;

        CUIXml xml;
        xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "hud_ui_3d.xml");
        CUIXmlInitBase::InitWindow(xml, tag, 0, this);

        string256 canvas_path;
        xr_sprintf(canvas_path, "%s:canvas", tag);

        m_canvas = xr_new<CUIWindow>("3D HUD UI canvas");
        CUIXmlInitBase::InitWindow(xml, canvas_path, 0, m_canvas);
        m_canvas->SetAutoDelete(true);
        AttachChild(m_canvas);

        m_attach_bone = pSettings->r_string(m_hud_item->m_sect_name, "hud_ui_attach_bone");
        const Fvector position = pSettings->r_fvector3(m_hud_item->m_sect_name, "hud_ui_pos");
        Fvector rotation = pSettings->r_fvector3(m_hud_item->m_sect_name, "hud_ui_rot");
        rotation.mul(PI / 180.f);
        m_transform.setHPB(rotation.x, rotation.y, rotation.z);
        m_transform.translate_over(position);
    }

    CUIWindow* Canvas() const { return m_canvas; }

    void Draw() override
    {
        if (!m_hud_item || !m_hud_item->m_model || !m_canvas)
            return;

        const u16 bone_id = m_hud_item->m_model->LL_BoneID(m_attach_bone);
        if (bone_id == BI_NONE)
            return;

        Fmatrix world;
        world.mul(m_hud_item->m_item_transform, m_hud_item->m_model->LL_GetTransform(bone_id));
        world.mulB_43(m_transform);
        Frect canvas;
        m_canvas->GetAbsoluteRect(canvas);
        hud_unmirror_canvas(world, canvas);

        const IUIRender::ePointType previous_point_type = UI().m_currentPointType;
        UI().m_currentPointType = IUIRender::pttLIT;
        GEnv.UIRender->SetWorld(world);

        inherited::Draw();

        Frect canvas_rect;
        m_canvas->GetAbsoluteRect(canvas_rect);
        UI().ScreenFrustumLIT().CreateFromRect(canvas_rect);

        UI().m_currentPointType = previous_point_type;
    }

    void Update() override
    {
        if (m_canvas)
            inherited::Update();
    }
};

CHudItem::CHudItem()
{
    m_animation_slot = u32(-1);
    EnableHudInertion(TRUE);
    AllowHudInertion(TRUE);
    m_current_motion_def = nullptr;
    m_startedMotionState = u32(-1);
    m_started_rnd_anim_idx = u8(-1);
}

IFactoryObject* CHudItem::_construct()
{
    m_object = smart_cast<CPhysicItem*>(this);
    VERIFY(m_object);

    m_item = smart_cast<CInventoryItem*>(this);
    VERIFY(m_item);

    return (m_object);
}

CHudItem::~CHudItem() { xr_delete(m_hud_ui); }
void CHudItem::Load(cpcstr section)
{
    //загрузить hud, если он нужен
    hud_sect = pSettings->read_if_exists<pcstr>(section, "hud", nullptr);

    if (m_animation_slot != u32(-1)) // if it has default hardcoded slot, then don't crash
        pSettings->read_if_exists(m_animation_slot, section, "animation_slot");
    else // if it doesn't, then crash if line is missing from config
        m_animation_slot = pSettings->r_u32(section, "animation_slot");

    m_sounds.LoadSound(section, "snd_bore", "sndBore", true, HudSoundUse(sg_SourceType, "handling"));

    if (hud_sect.size())
        m_hud_ui_tag = pSettings->read_if_exists<pcstr>(hud_sect, "hud_ui_xml_tag_name", nullptr);
}

void CHudItem::PlaySound(LPCSTR alias, const Fvector& position)
{
    m_sounds.PlaySound(alias, position, object().H_Root(), !!GetHUDmode());
}

//Alundaio: Play at index
void CHudItem::PlaySound(pcstr alias, const Fvector& position, u8 index)
{
    m_sounds.PlaySound(alias, position, object().H_Root(), !!GetHUDmode(), false, index);
}
//-Alundaio

// On its own, or in the hands of its carrier until it is put away; put away it still hangs where it is attached.
bool CHudItem::ShownInWorld() const
{
    if (!object().H_Parent() || !IsHidden())
        return true;
    // In a box or in another item it is not seen at all.
    const CInventoryOwner* const owner = smart_cast<const CInventoryOwner*>(object().H_Parent());
    return owner && owner->attached(m_item);
}

void CHudItem::SwitchState(u32 S)
{
    SetNextState(S);

    if (!object().getDestroy())
    {
        // !!! Just single entry for given state !!!
        Level().Post({ GE_WPN_STATE_CHANGE, object().ID(), GameEvent::ItemState{ u8(S) } });
    }
}

void CHudItem::OnEvent(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_WPN_STATE_CHANGE: OnStateSwitch(event.as<GameEvent::ItemState>().state, GetState()); break;
    }
}

void CHudItem::OnStateSwitch(u32 S, u32 oldState)
{
    SetState(S);
    // whatever leaves idle ends the sprint as far as its transitions go
    if (S != eIdle)
        m_sprint_latched = m_transition_running = false;

    switch (S)
    {
    case eBore:
        SetPending(FALSE);

        PlayAnimBore();
        if (HudItemData())
        {
            Fvector P = HudItemData()->m_item_transform.c;
            m_sounds.PlaySound("sndBore", P, object().H_Root(), !!GetHUDmode(), false, m_started_rnd_anim_idx);
        }

        break;
    }
}

void CHudItem::OnAnimationEnd(u32 state)
{
    if (IPlayer* const player = HoldingActor())
    {
        if (const auto& listener = player->body().callback(GameObject::eActorHudAnimationEnd))
            listener(smart_cast<CGameObject*>(this)->lua_game_object(), hud_sect.c_str(), m_current_motion.c_str(),
                state, animation_slot());
    }
    switch (state)
    {
    case eBore: { SwitchState(eIdle);
    }
    break;
    }
}

void CHudItem::PlayAnimBore() { PlayHUDMotion("anm_bore", "anim_idle", TRUE, this, GetState()); }
bool CHudItem::ActivateItem()
{
    OnActiveItem();
    return true;
}

void CHudItem::DeactivateItem() { OnHiddenItem(); }
void CHudItem::OnMoveToRuck(const SInvItemPlace& prev) { SwitchState(eHidden); }
void CHudItem::SendDeactivateItem() { SendHiddenItem(); }
void CHudItem::SendHiddenItem()
{
    if (!object().getDestroy())
    {
        Level().Post({ GE_WPN_STATE_CHANGE, object().ID(), GameEvent::ItemState{ u8(eHiding) } });
    }
}

void CHudItem::UpdateCL()
{
    if (!m_hud_ui && m_hud_ui_tag.size())
    {
        if (attachable_hud_item* hud_item = HudItemData())
        {
            m_hud_ui = xr_new<CUIHudUI>();
            m_hud_ui->Load(hud_item, m_hud_ui_tag.c_str());
        }
    }

    if (m_hud_ui)
        m_hud_ui->Update();

    UpdateTimeline();
}

namespace
{
// A press a busy item keeps for a moment, and the moment of a state from which on it may end that state.
struct KeptCommand
{
    u16 command;
    combat::Moment ends;
};
constexpr KeptCommand kept_commands[] = {
    {kWPN_FIRE, combat::Moment::Fire},
    {kWPN_ZOOM, combat::Moment::Aim},
    {kWPN_RELOAD, combat::Moment::Reload},
};
} // namespace

bool CHudItem::Action(u16 cmd, u32 flags)
{
    const bool kept = std::ranges::contains(kept_commands, cmd, &KeptCommand::command);
    if (kept && flags & CMD_START)
    {
        m_input.forget(cmd);
        if (!Listens(cmd) && HoldingActor())
            m_input.press(cmd, Device.dwTimeGlobal);
    }
    else if (kept)
        m_input.release(cmd, TapCounts(cmd));
    return false;
}

void CHudItem::UpdateTimeline()
{
    bool ended = false;
    if (m_timeline.running())
    {
        m_timeline.move_to(Device.dwTimeGlobal);
        Act();
        if (!m_timeline.over() && CutByPlayer())
        {
            m_timeline.finish();
            Act();
        }
        ended = m_timeline.over();
        if (ended)
        {
            m_input.wait(std::min(Device.dwTimeGlobal, m_timeline.till()));
            EndMotion();
        }
    }
    if (m_input.empty())
        return;

    GiveKeptPress();
    // The state after the one that has ended comes with the next frame.
    if (!ended)
        m_input.wait(Device.dwTimeGlobal);
}

void CHudItem::Act()
{
    while (const auto moment = m_timeline.next())
    {
        if (*moment == combat::Moment::Act)
            OnStateAct(m_startedMotionState);
    }
}

void CHudItem::EndMotion()
{
    m_timeline.stop();
    m_current_motion_def = nullptr;
    // a sprint transition hands over to the idle cycle the movement calls for now
    if (std::exchange(m_transition_running, false) && GetState() == eIdle)
        PlayAnimIdle();
    else
        OnAnimationEnd(m_startedMotionState);
}

void CHudItem::FinishState()
{
    if (!ActTakesWholeMotion(m_startedMotionState))
    {
        m_timeline.finish();
        Act();
    }
    if (m_timeline.running())
        EndMotion();
    else
        OnAnimationEnd(GetState());
}

// The player asks for an action that may end the state from here on.
bool CHudItem::CutByPlayer() const
{
    if (m_input.any([this](u16 cmd) {
            return m_timeline.given(std::ranges::find(kept_commands, cmd, &KeptCommand::command)->ends);
        }))
        return true;

    if (!m_timeline.given(combat::Moment::Sprint))
        return false;
    const IPlayer* const player = HoldingActor();
    return player && player->MovingState() & ACTOR_DEFS::mcSprint;
}

void CHudItem::GiveKeptPress()
{
    if (IsHidden() || IsHiding() || !item().m_pInventory || item().m_pInventory->ActiveItem() != &item())
    {
        m_input.clear();
        return;
    }
    if (const auto press = m_input.take([this](u16 cmd) { return Listens(cmd); }))
    {
        CInventory& inventory = *item().m_pInventory;
        inventory.Action(press->action, CMD_START);
        if (press->released)
            inventory.Action(press->action, CMD_STOP);
    }
}

void CHudItem::render_item_3d_ui()
{
    if (m_hud_ui)
        m_hud_ui->Paint();
}

bool CHudItem::render_item_3d_ui_query() { return m_hud_ui; }

CUIWindow* CHudItem::Get3dUI() const { return m_hud_ui ? m_hud_ui->Canvas() : nullptr; }

void CHudItem::Reset3dUI()
{
    xr_delete(m_hud_ui);

    if (!m_hud_ui_tag.size())
        return;

    if (attachable_hud_item* hud_item = HudItemData())
    {
        m_hud_ui = xr_new<CUIHudUI>();
        m_hud_ui->Load(hud_item, m_hud_ui_tag.c_str());
    }
}

void CHudItem::OnH_A_Chield()
{
    if (hud_sect.size() && HoldingActor())
        player_hud::announce_item(hud_sect);
}
void CHudItem::OnH_B_Chield() { StopCurrentAnimWithoutCallback(); }
void CHudItem::OnH_B_Independent(bool just_before_destroy)
{
    m_sounds.StopAllSounds();
    UpdateXForm();

    // next code was commented
    // SetHudItemData			(NULL);
}

void CHudItem::OnH_A_Independent()
{
    if (HudItemData())
        g_player_hud->detach_item(this);
    StopCurrentAnimWithoutCallback();
}

void CHudItem::on_b_hud_detach() { m_sounds.StopAllSounds(); }
void CHudItem::on_a_hud_attach()
{
    if (m_current_motion_def)
    {
        PlayHUDMotion_noCB(m_current_motion, FALSE, hud_takeover::snaps);
    }
    else
    {
    }
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, BOOL bMixIn, CHudItem* W, u32 state)
{
    // A movement change that lands on the cycle already playing (another direction, the walk key)
    // keeps it running: replayed, it started over from its first frame against itself.
    if (m_movement_reselect && M == m_current_motion && m_current_motion_def && !(m_current_motion_def->flags & esmStopAtEnd) &&
        !m_timeline.running())
        return 0;

    // The hands go on from the pose they are in into every idle, and out of a clip cut short by putting the item away.
    const hud_takeover takeover = StateSnapsIn(state) ? hud_takeover::snaps :
        state == eIdle || (state == eHiding && m_timeline.running()) ? hud_takeover::carried : hud_takeover::by_kind;
    const shared_str transition = state == eIdle && HudItemData() ? SprintTransition(M) : shared_str{};
    const shared_str& motion = transition.size() ? transition : M;
    u32 anim_time = SaidLength(motion);
    if (anim_time && !isHUDAnimationExist(motion.c_str()))
    {
        m_current_motion = motion;
        m_current_motion_def = nullptr;
        m_started_rnd_anim_idx = 0;
    }
    else
        anim_time = PlayHUDMotion_noCB(motion, bMixIn, takeover);
    m_transition_running = transition.size() && anim_time;
    // A cycle the section names but the hands do not carry plays nothing (a mod's hud section, a rig
    // swapped under the item). A draw, a holster or a reload left without its end kept the item pending
    // for good; such a state ends after the time an item out of sight gets for a missing motion.
    if (!anim_time && !StateOutlivesMotion(state) && HudCycleMissing(motion))
        anim_time = g_hands_data->missing_motion;

    if (!anim_time)
    {
        m_timeline.stop();
        return 0;
    }
    m_startedMotionState = state;
    m_timeline.start(Device.dwTimeGlobal, anim_time);
    MarkTimeline();
    return anim_time;
}

// How long the state of a motion the hands do not have lasts, by the hud section; 0: it does not say.
u32 CHudItem::SaidLength(const shared_str& motion) const
{
    const HudMarks* said = def_of<HudMarksDef>(HudSection()).of(motion);
    return said ? u32(said->length * 1000.f) : 0;
}

// The hud section has the first word on a moment, the marks of the motion the second.
void CHudItem::MarkTimeline()
{
    using combat::Moment;
    u32 named = 0;
    if (const HudMarks* said = def_of<HudMarksDef>(HudSection()).of(m_current_motion))
    {
        for (const auto& [moment, part] : said->marks)
        {
            m_timeline.add(moment, u32(part * float(m_timeline.till() - m_timeline.from())));
            named |= 1u << u32(moment);
        }
    }
    if (!m_current_motion_def || m_current_motion_def->marks.empty())
        return;
    // A mark lies in the time of the file, and the state goes by as fast as the motion is played.
    const attachable_hud_item* const shown = HudItemData();
    const float rate =
        m_current_motion_def->Speed() * (shown ? shown->cycle_speed(m_current_motion.c_str()) : 1.f);
    if (rate < EPS_L)
        return;
    for (const motion_marks& mark : m_current_motion_def->marks)
    {
        std::optional<Moment> moment = combat::moment_named(mark.name.size() ? mark.name.c_str() : "");
        if (!moment && EveryMarkActs(m_startedMotionState))
            moment = Moment::Act;
        if (!moment || named & 1u << u32(*moment))
            continue;
        // Intervals that touch are one mark.
        float till = -1.f;
        for (const auto& [from, to] : mark.all())
        {
            if (from > till)
                m_timeline.add(*moment, u32(iCeil(std::max(from, 0.f) * 1000.f / rate)));
            till = std::max(till, to);
        }
    }
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, const shared_str& M2, BOOL bMixIn, CHudItem* W, u32 state)
{
    u32 time = 0;

    if (isHUDAnimationExist(M.c_str()))
        time = PlayHUDMotion(M, bMixIn, W, state);
    else if (isHUDAnimationExist(M2.c_str()))
        time = PlayHUDMotion(M2, bMixIn, W, state);
    // named by the section, absent from the hands: played as nothing, so that the state still ends
    else if (HudCycleMissing(M) || SaidLength(M))
        time = PlayHUDMotion(M, bMixIn, W, state);
    else if (HudCycleMissing(M2))
        time = PlayHUDMotion(M2, bMixIn, W, state);

    return time;
}

bool CHudItem::HudCycleMissing(const shared_str& anim_name) const
{
    if (const attachable_hud_item* data = HudItemData())
        return data->cycle_missing(anim_name);
    // out of sight (the draw starts before the hud item is attached) the pooled item answers
    if (!g_player_hud || !HudSection().size())
        return false;
    const attachable_hud_item* pooled = g_player_hud->create_hud_item(HudSection());
    return pooled && pooled->cycle_missing(anim_name);
}

u32 CHudItem::PlayHUDMotion_noCB(const shared_str& motion_name, BOOL bMixIn, hud_takeover takeover)
{
    m_current_motion = motion_name;

    if (bDebug && item().m_pInventory)
    {
        Msg("-[%s] as[%d] [%d]anim_play [%s][%d]", HudItemData() ? "HUD" : "Simulating",
            item().m_pInventory->GetActiveSlot(), item().object_id(), motion_name.c_str(), Device.dwFrame);
    }
    if (HudItemData())
    {
        return HudItemData()->anim_play(motion_name, bMixIn, m_current_motion_def, m_started_rnd_anim_idx, takeover);
    }
    else
    {
        m_started_rnd_anim_idx = 0;
        return g_player_hud->motion_length(motion_name, HudSection(), m_current_motion_def);
    }
}

void CHudItem::StopCurrentAnimWithoutCallback()
{
    m_timeline.stop();
    m_current_motion_def = nullptr;
}

IPlayer* CHudItem::HoldingActor() const { return player_of(object().H_Parent()); }
IRenderable& CHudItem::DrawnAs(IRenderable& /*hands*/) { return object(); }

BOOL CHudItem::GetHUDmode()
{
    const IPlayer* const player = HoldingActor();
    return player && player->HUDview() && HudItemData();
}

void CHudItem::RestHands(bool cut_clip)
{
    if (GetState() == eIdle && (cut_clip || !m_timeline.running()))
        PlayAnimIdle();
}

void CHudItem::PlayAnimIdle()
{
    if (TryPlayAnimIdle())
        return;

    PlayHUDMotion("anm_idle", "anim_idle", TRUE, nullptr, GetState());
}

bool CHudItem::TryPlayAnimIdle()
{
    if (MovingAnimAllowedNow())
    {
        IPlayer* const player = HoldingActor();
        if (player)
        {
            CEntity::SEntityState st;
            player->body().g_State(st);
            if (st.bSprint)
            {
                PlayAnimIdleSprint();
                return true;
            }
            if (player->AnyMove())
            {
                const shared_str clip = MovingClip(st.bCrouch);
                if (isHUDAnimationExist(clip.c_str()))
                {
                    PlayHUDMotion(clip, true, nullptr, GetState());
                    return true;
                }
            }
        }
    }
    return false;
}

//AVO: check if animation exists
bool CHudItem::isHUDAnimationExist(pcstr anim_name, bool silent) const
{
    if (const auto* data = HudItemData()) // First person
    {
        if (data->has_cycle(anim_name))
            return true;
    }
    else if (HudSection().c_str()) // Third person
    {
        const CMotionDef* temp_motion_def;
        if (g_player_hud->motion_length(anim_name, HudSection(), temp_motion_def) > g_hands_data->missing_motion)
            return true;
    }
    else
        return false; // No hud section, no warning
    return false;
}

pcstr CHudItem::WhichHUDAnimationExist(pcstr anim_name, pcstr anim_name2, bool silent) const
{
    if (isHUDAnimationExist(anim_name, silent))
        return anim_name;
    if (isHUDAnimationExist(anim_name2, silent))
        return anim_name2;
    return nullptr;
}

shared_str CHudItem::MovingClip(bool crouched) const { return crouched ? "anm_idle_moving_crouch" : "anm_idle_moving"; }

void CHudItem::PlayAnimIdleSprint()
{
    if (cpcstr anim_name = WhichHUDAnimationExist("anm_idle_sprint", "anim_idle_sprint"))
        PlayHUDMotion(anim_name, true, nullptr, GetState());
    else
        PlayHUDMotion("anm_idle", "anim_idle", true, nullptr, GetState());
}

void CHudItem::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd)
{
    if (GetState() == eIdle && !m_timeline.running())
    {
        if ((cmd == ACTOR_DEFS::mcSprint) || (cmd == ACTOR_DEFS::mcAnyMove))
        {
            m_movement_reselect = true;
            PlayAnimIdle();
            m_movement_reselect = false;
            ResetSubStateTime();
        }
    }
}

shared_str CHudItem::SprintTransition(const shared_str& motion)
{
    constexpr std::string_view sprint = "anm_idle_sprint";
    const std::string_view name = motion.c_str() ? motion.c_str() : "";
    const bool transition = name.starts_with("anm_idle_sprint_start") || name.starts_with("anm_idle_sprint_end");
    const bool sprinting = name.starts_with(sprint) && !transition;
    // only idle cycles take part: a sprint begins with its sprint cycle and ends with any other idle
    if (transition || !name.starts_with("anm_idle") || sprinting == m_sprint_latched)
        return {};
    m_sprint_latched = sprinting;
    // Raised to aim, or into a clip of its own, the sprint is over without its end clip: that would
    // hold the aim back, and a clip that stops at its end has its own way out.
    const CMotionDef* target = nullptr;
    if (!sprinting && (name.starts_with("anm_idle_aim") || g_player_hud->motion_length(motion, HudSection(), target)))
        return {};
    if (sprinting)
        m_sprint_suffix = name.substr(sprint.size());
    string256 clip;
    xr_sprintf(clip, "%s%s", sprinting ? "anm_idle_sprint_start" : "anm_idle_sprint_end", m_sprint_suffix.c_str());
    // only a clip that stops at its end hands over; a cycle under that name would never end
    const CMotionDef* md = nullptr;
    if (!isHUDAnimationExist(clip, true) || !g_player_hud->motion_length(clip, HudSection(), md))
        return {};
    return clip;
}

extern float psHUD_FOV;
void CHudItem::TransformPosFromWorldToHud(Fvector& worldPos)
{
    IPlayer* const actor = HoldingActor();

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        const Fmatrix trans = actor->Cameras().hands().matrix();
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        env::frame().weather.far_plane);

    mView.transform_tiny(worldPos);
    hud_project.transform_tiny(worldPos);

    Fmatrix().set(Device.mProject).invert().transform_tiny(worldPos);
    Fmatrix().set(mView).invert().transform_tiny(worldPos);
}

void CHudItem::TransformDirFromWorldToHud(Fvector& worldDir)
{
    IPlayer* const actor = HoldingActor();

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        const Fmatrix trans = actor->Cameras().hands().matrix();
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        env::frame().weather.far_plane);

    mView.transform_dir(worldDir);
    hud_project.transform_dir(worldDir);

    Fmatrix().set(Device.mProject).invert().transform_dir(worldDir);
    Fmatrix().set(mView).invert().transform_dir(worldDir);
}

attachable_hud_item* CHudItem::HudItemData() const { return g_player_hud ? g_player_hud->attached(*this) : nullptr; }

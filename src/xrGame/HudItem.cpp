#include "StdAfx.h"
#include "HudItem.h"
#include "physic_item.h"
#include "Actor.h"
#include "ActorEffector.h"
#include "Missile.h"
#include "xrMessages.h"
#include "Level.h"
#include "Inventory.h"
#include "inventory_item.h"
#include "xrEngine/CameraBase.h"
#include "player_hud.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/Animation/Motion.hpp"
#include "xrNetServer/NET_Messages.h"

#include "xrUICore/ui_base.h"
#include "xrUICore/Windows/UIWindow.h"
#include "Include/xrRender/UIRender.h"
#include "ui/UIXmlInit.h"
#include "xrUICore/XML/xrUIXmlParser.h"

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
        CUIXmlInit::InitWindow(xml, tag, 0, this);

        string256 canvas_path;
        xr_sprintf(canvas_path, "%s:canvas", tag);

        m_canvas = xr_new<CUIWindow>("3D HUD UI canvas");
        CUIXmlInit::InitWindow(xml, canvas_path, 0, m_canvas);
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
        GEnv.UIRender->CacheSetXformWorld(world);
        GEnv.UIRender->CacheSetCullMode(IUIRender::cmNONE);

        inherited::Draw();

        Frect canvas_rect;
        m_canvas->GetAbsoluteRect(canvas_rect);
        UI().ScreenFrustumLIT().CreateFromRect(canvas_rect);

        UI().m_currentPointType = previous_point_type;
        GEnv.UIRender->CacheSetCullMode(IUIRender::cmCCW);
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
    RenderHud(TRUE);
    EnableHudInertion(TRUE);
    AllowHudInertion(TRUE);
    m_bStopAtEndAnimIsRunning = false;
    m_current_motion_def = nullptr;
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

    m_sounds.LoadSound(section, "snd_bore", "sndBore", true);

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

void CHudItem::renderable_Render(u32 context_id, IRenderable* root)
{
    UpdateXForm();
    const bool _hud_render = root && root->renderable_HUD() && GetHUDmode();

    if (_hud_render && !IsHidden())
    {
    }
    else
    {
        if (!object().H_Parent() || (!_hud_render && !IsHidden()))
        {
            on_renderable_Render(context_id, root);
        }
        else if (object().H_Parent())
        {
            CInventoryOwner* owner = smart_cast<CInventoryOwner*>(object().H_Parent());
            VERIFY(owner);
            CInventoryItem* self = smart_cast<CInventoryItem*>(this);
            if (owner->attached(self))
                on_renderable_Render(context_id, root);
        }
    }
}

void CHudItem::SwitchState(u32 S)
{
    if (OnClient())
        return;

    SetNextState(S);

    if (object().Local() && !object().getDestroy())
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        object().u_EventGen(P, GE_WPN_STATE_CHANGE, object().ID());
        P.w_u8(u8(S));
        object().u_EventSend(P);
    }
}

void CHudItem::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_WPN_STATE_CHANGE:
    {
        u8 S;
        P.r_u8(S);
        OnStateSwitch(u32(S), GetState());
    }
    break;
    }
}

void CHudItem::OnStateSwitch(u32 S, u32 oldState)
{
    SetState(S);
    // whatever leaves idle ends the sprint as far as its transitions go
    if (S != eIdle)
        m_sprint_latched = m_transition_running = false;

    if (object().Remote())
        SetNextState(S);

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
    if (const auto actor = smart_cast<CActor*>(object().H_Parent()))
    {
        actor->callback(GameObject::eActorHudAnimationEnd)(
            smart_cast<CGameObject*>(this)->lua_game_object(),
            hud_sect.c_str(), m_current_motion.c_str(), state, animation_slot());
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
        NET_Packet P;
        object().u_EventGen(P, GE_WPN_STATE_CHANGE, object().ID());
        P.w_u8(u8(eHiding));
        object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
    }
}

void CHudItem::UpdateHudAdditonal(Fmatrix& hud_trans) {}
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

    // A cycle the hands do not carry has no definition and no marks, only the time it was given.
    if (m_bStopAtEndAnimIsRunning)
    {
        if (m_current_motion_def && !m_current_motion_def->marks.empty())
        {
            const float motion_prev_time = ((float)m_dwMotionCurrTm - (float)m_dwMotionStartTm) / 1000.0f;
            const float motion_curr_time = ((float)Device.dwTimeGlobal - (float)m_dwMotionStartTm) / 1000.0f;

            for (const motion_marks& M : m_current_motion_def->marks)
            {
                if (M.is_empty())
                    continue;

                const motion_marks::interval* Iprev = M.pick_mark(motion_prev_time);
                const motion_marks::interval* Icurr = M.pick_mark(motion_curr_time);
                if (!Iprev && Icurr)
                    OnMotionMark(m_startedMotionState, M);
            }
        }

        m_dwMotionCurrTm = Device.dwTimeGlobal;
        if (m_dwMotionCurrTm > m_dwMotionEndTm)
        {
            m_current_motion_def = nullptr;
            m_dwMotionStartTm = 0;
            m_dwMotionEndTm = 0;
            m_dwMotionCurrTm = 0;
            m_bStopAtEndAnimIsRunning = false;
            // a sprint transition hands over to the idle cycle the movement calls for now
            if (std::exchange(m_transition_running, false) && GetState() == eIdle)
                PlayAnimIdle();
            else
                OnAnimationEnd(m_startedMotionState);
        }
    }
}

void CHudItem::render_item_3d_ui()
{
    if (m_hud_ui)
        m_hud_ui->Draw();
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

void CHudItem::OnH_A_Chield() {}
void CHudItem::OnH_B_Chield() { StopCurrentAnimWithoutCallback(); }
void CHudItem::OnH_B_Independent(bool just_before_destroy)
{
    m_sounds.StopAllSounds();
    UpdateXForm();

    // next code was commented
    /*
    if(HudItemData() && !just_before_destroy)
    {
        object().XFORM().set( HudItemData()->m_item_transform );
    }

    if (HudItemData())
    {
        g_player_hud->detach_item(this);
        Msg("---Detaching hud item [%s][%d]", this->HudSection().c_str(), this->object().ID());
    }*/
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
        PlayHUDMotion_noCB(m_current_motion, FALSE);
#ifdef DEBUG
//		Msg("continue playing [%s][%d]",m_current_motion.c_str(), Device.dwFrame);
#endif // #ifdef DEBUG
    }
    else
    {
#ifdef DEBUG
//		Msg("no active motion");
#endif // #ifdef DEBUG
    }
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, BOOL bMixIn, CHudItem* W, u32 state)
{
    // A movement change that lands on the cycle already playing (another direction, the walk key)
    // keeps it running: replayed, it started over from its first frame against itself.
    if (m_movement_reselect && M == m_current_motion && m_current_motion_def && !(m_current_motion_def->flags & esmStopAtEnd) &&
        !m_bStopAtEndAnimIsRunning)
        return 0;

    const shared_str transition = state == eIdle && HudItemData() ? SprintTransition(M) : shared_str{};
    const shared_str& motion = transition.size() ? transition : M;
    u32 anim_time = PlayHUDMotion_noCB(motion, bMixIn);
    m_transition_running = transition.size() && anim_time;
    // A cycle the section names but the hands do not carry plays nothing (a mod's hud section, a rig
    // swapped under the item). A draw, a holster or a reload left without its end kept the item pending
    // for good; such a state ends after the 100 ms an item out of sight gets for a missing motion.
    if (!anim_time && !StateOutlivesMotion(state) && HudCycleMissing(motion))
        anim_time = 100;
    if (anim_time > 0)
    {
        m_bStopAtEndAnimIsRunning = true;
        m_dwMotionStartTm = Device.dwTimeGlobal;
        m_dwMotionCurrTm = m_dwMotionStartTm;
        m_dwMotionEndTm = m_dwMotionStartTm + anim_time;
        m_startedMotionState = state;
    }
    else
        m_bStopAtEndAnimIsRunning = false;

    return anim_time;
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, const shared_str& M2, BOOL bMixIn, CHudItem* W, u32 state)
{
    u32 time = 0;

    if (isHUDAnimationExist(M.c_str()))
        time = PlayHUDMotion(M, bMixIn, W, state);
    else if (isHUDAnimationExist(M2.c_str()))
        time = PlayHUDMotion(M2, bMixIn, W, state);
    // named by the section, absent from the hands: played as nothing, so that the state still ends
    else if (HudCycleMissing(M))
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

u32 CHudItem::PlayHUDMotion_noCB(const shared_str& motion_name, BOOL bMixIn)
{
    m_current_motion = motion_name;

    if (bDebug && item().m_pInventory)
    {
        Msg("-[%s] as[%d] [%d]anim_play [%s][%d]", HudItemData() ? "HUD" : "Simulating",
            item().m_pInventory->GetActiveSlot(), item().object_id(), motion_name.c_str(), Device.dwFrame);
    }
    if (HudItemData())
    {
        return HudItemData()->anim_play(motion_name, bMixIn, m_current_motion_def, m_started_rnd_anim_idx);
    }
    else
    {
        m_started_rnd_anim_idx = 0;
        return g_player_hud->motion_length(motion_name, HudSection(), m_current_motion_def);
    }
}

void CHudItem::StopCurrentAnimWithoutCallback()
{
    m_dwMotionStartTm = 0;
    m_dwMotionEndTm = 0;
    m_dwMotionCurrTm = 0;
    m_bStopAtEndAnimIsRunning = false;
    m_current_motion_def = nullptr;
}

BOOL CHudItem::GetHUDmode()
{
    if (object().H_Parent())
    {
        CActor* A = smart_cast<CActor*>(object().H_Parent());
        return (A && A->HUDview() && HudItemData());
    }
    else
        return FALSE;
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
        CActor* pActor = smart_cast<CActor*>(object().H_Parent());
        if (pActor)
        {
            CEntity::SEntityState st;
            pActor->g_State(st);
            if (st.bSprint)
            {
                PlayAnimIdleSprint();
                return true;
            }
            if (pActor->AnyMove())
            {
                if (!st.bCrouch && isHUDAnimationExist("anm_idle_moving"))
                {
                    PlayAnimIdleMoving();
                    return true;
                }
                if (st.bCrouch && isHUDAnimationExist("anm_idle_moving_crouch"))
                {
                    PlayAnimIdleMovingCrouch();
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
        string256 anim_name_r;
        const bool is_16x9 = UI().is_widescreen();
        const u16 attach_place_idx = data->m_attach_place_idx;
        xr_sprintf(anim_name_r, "%s%s", anim_name, (attach_place_idx == 1 && is_16x9) ? "_16x9" : "");
        if (data->m_hand_motions.find_motion(anim_name_r))
            return true;
    }
    else if (HudSection().c_str()) // Third person
    {
        const CMotionDef* temp_motion_def;
        if (g_player_hud->motion_length(anim_name, HudSection(), temp_motion_def) > 100)
            return true;
    }
    else
        return false; // No hud section, no warning
#ifdef DEBUG
    if (!silent)
        Msg("~ [WARNING] ------ Animation [%s] does not exist in [%s]", anim_name, HudSection().c_str());
#endif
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

void CHudItem::PlayAnimIdleMovingCrouch() { PlayHUDMotion("anm_idle_moving_crouch", "anim_idle", true, nullptr, GetState()); }
void CHudItem::PlayAnimIdleMoving() { PlayHUDMotion("anm_idle_moving", "anim_idle", true, nullptr, GetState()); }

void CHudItem::PlayAnimIdleSprint()
{
    if (cpcstr anim_name = WhichHUDAnimationExist("anm_idle_sprint", "anim_idle_sprint"))
        PlayHUDMotion(anim_name, true, nullptr, GetState());
    else
        PlayHUDMotion("anm_idle", "anim_idle", true, nullptr, GetState());
}

void CHudItem::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd)
{
    if (GetState() == eIdle && !m_bStopAtEndAnimIsRunning)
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

extern ENGINE_API float psHUD_FOV;
void CHudItem::TransformPosFromWorldToHud(Fvector& worldPos)
{
    CActor* actor = smart_cast<CActor*>(object().H_Parent());

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        Fmatrix trans;
        actor->Cameras().hud_camera_Matrix(trans);
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        g_pGamePersistent->Environment().CurrentEnv.far_plane);

    mView.transform_tiny(worldPos);
    hud_project.transform_tiny(worldPos);

    Fmatrix().set(Device.mProject).invert().transform_tiny(worldPos);
    Fmatrix().set(mView).invert().transform_tiny(worldPos);
}

void CHudItem::TransformDirFromWorldToHud(Fvector& worldDir)
{
    CActor* actor = smart_cast<CActor*>(object().H_Parent());

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        Fmatrix trans;
        actor->Cameras().hud_camera_Matrix(trans);
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        g_pGamePersistent->Environment().CurrentEnv.far_plane);

    mView.transform_dir(worldDir);
    hud_project.transform_dir(worldDir);

    Fmatrix().set(Device.mProject).invert().transform_dir(worldDir);
    Fmatrix().set(mView).invert().transform_dir(worldDir);
}

attachable_hud_item* CHudItem::HudItemData() const
{
    attachable_hud_item* hi = nullptr;
    if (!g_player_hud)
        return hi;

    hi = g_player_hud->attached_item(0);
    if (hi && hi->m_parent_hud_item == this)
        return hi;

    hi = g_player_hud->attached_item(1);
    if (hi && hi->m_parent_hud_item == this)
        return hi;

    return nullptr;
}

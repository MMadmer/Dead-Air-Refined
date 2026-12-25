#include "StdAfx.h"
#include "interface/HUDManager.h"
#include "xrCore/Prof.h"
#include "interface/HUDTarget.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_input.h"
#include "interface/MainMenu.h"
#include "interface/ui/UISaveIndicator.h"
#include "item/Grenade.h"
#include "interface/GameUI.h"
#include "xrUICore/Cursor/UICursor.h"
#include "object/game_cl_base.h"
#include "player/da_pda3d.h"
#include "item/player_hud.h"
#include "object/seats/Seat.h"
#include "interface/ui/UIPdaWnd.h"
#include "xrUICore/Static/UIStatic.h"
#include "base/actor_defs.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "interface/HUDCrosshair.h"
#include "player/InteractionFocus.h"
#include "interface/UIDialogHolder.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/Windows/UIWindow.h"

extern CGameUI* CurrentGameUI() { return HUD().GetGameUI(); }

//--------------------------------------------------------------------
CHUDManager::CHUDManager() : m_pHUDTarget(xr_new<CHUDTarget>())
{
    // A controller psy hit and a bloodsucker execution hide the HUD for the duration of the
    // attack and restore it when the attack ends. psHUD_Flags is engine-global, so loading a
    // save mid-attack destroys the attacker without ever restoring the flag and the player is
    // left with no HUD until another attack completes. The manager is rebuilt with the level,
    // so this is the point where a session can no longer owe anyone a restore.
    psHUD_Flags.set(HUD_DRAW_RT2, TRUE);
}
//--------------------------------------------------------------------
CHUDManager::~CHUDManager()
{
    OnDisconnected();

    if (pUIGame)
        pUIGame->UnLoad();

    xr_delete(pUIGame);
    xr_delete(m_pHUDTarget);
    xr_delete(m_pda_rt_dbg);
}

//--------------------------------------------------------------------
void CHUDManager::OnFrame()
{
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return;

    if (!b_online)
        return;

    const Prof::Zone zone("windows");
    da_pda3d::update();

    if (pUIGame)
        pUIGame->OnFrame();

}
//--------------------------------------------------------------------

bool need_render_hud()
{
    IGameObject* O = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
    if (!O)
        return false;

    if (const CActor* const A = smart_cast<CActor*>(O))
        return A->HUDview() && A->g_Alive();

    // The world is seen from an object somebody sits on: there are no hands of its own.
    const auto* const object = smart_cast<CGameObject*>(O);
    return !object || !object->part<Parts::Seats>();
}

void CHUDManager::Tell_Scene(bool actor_shadow)
{
    m_body_parts.clear();
    m_hands_parts.clear();
    IGameObject* viewer = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
    if (!viewer)
        return;

    CActor* A = smart_cast<CActor*>(viewer);
    if (A)
    {
        // The legs mesh stays off for the landing roll and while a script owns the camera (the ledge
        // climb): the camera leaves the head, so the body would tumble or hang in the frame. The world
        // shadow comes from the separate caster (update_shadow_caster) and keeps going - a shadow that
        // is there beats a shadow that is right.
        if (pUIGame && A->g_Alive() && A->active_cam() == eacFirstEye && !(A->MovingState() & mcClimb) &&
            !A->IsFallRolling() && !A->script_cam())
            A->body_part(m_body_parts);
        A->update_shadow_caster(actor_shadow);
    }

    if (pUIGame && psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2 | HUD_DRAW_RT2) && need_render_hud())
        viewer->OnHUDDraw(m_hands_parts);
}

std::span<const ScenePart> CHUDManager::Actor_Shadow_Parts() const
{
    const CActor* A = smart_cast<const CActor*>(g_pGameLevel->CurrentViewEntity());
    return A ? A->shadow_parts() : std::span<const ScenePart>{};
}

std::span<const ScenePart> CHUDManager::Actor_Shadow_Parts(const Fvector& source, bool carried_light) const
{
    const CActor* A = smart_cast<const CActor*>(g_pGameLevel->CurrentViewEntity());
    return A ? A->shadow_parts(source, carried_light) : std::span<const ScenePart>{};
}

bool CHUDManager::RenderActiveItemUIQuery()
{
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return false;

    if (!psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        return false;

    if (!need_render_hud())
        return false;

    return (g_player_hud && g_player_hud->render_item_ui_query());
}

void CHUDManager::RenderActiveItemUI()
{
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return;

    g_player_hud->render_item_ui();
}

// ---- 3D PDA: the UI->texture pass -------------------------------------------------------
static CUIPdaWnd* pda_for_rt(CGameUI* ui_game, bool online)
{
    if (!online || !ui_game)
        return nullptr;
    if (!da_pda3d::want_rt())
        return nullptr;
    CUIPdaWnd* pda = ui_game->GetPdaMenuPtr();
    return (pda && pda->IsShown()) ? pda : nullptr;
}

bool CHUDManager::RenderPdaScreenUIQuery()
{
    if (!pda_for_rt(pUIGame, b_online))
        return false;
    // Throttle the "held in hands" stage: no cursor, no interaction - a ~15 Hz refresh is
    // indistinguishable there (the RT is persistent, a skipped frame keeps the last image,
    // and a skipped CUIPdaWnd::Draw queues no glyphs, so nothing leaks into the main frame).
    // Focused stage runs at full rate.
    if (!da_pda3d::ui_focused() && g_pda3d_dbg == 0)
    {
        static u32 next_frame = 0;
        if (Device.dwFrame < next_frame)
            return false;
        next_frame = Device.dwFrame + 4;
    }
    return true;
}

bool CHUDManager::RenderPdaScreenUI()
{
    CUIPdaWnd* pda = pda_for_rt(pUIGame, b_online);
    if (!pda)
        return false;

    // Same recipe as CMainMenu::OnRenderPPUI_main, and the exact bug IX-Ray shipped without:
    // the FONT FLUSH must happen while the PDA texture is still bound, or every glyph queued
    // here spills onto the backbuffer later and the screen shows a text-free dialog. No
    // pp_start: the RT is device-sized and the regular in-game scale must match the 2D
    // dialog pixel for pixel. Note the queue is naturally empty at this point - this pass
    // runs before any other UI Draw of the frame (CLevel::OnRender entry).
    pda->SetInRTPass(true);
    pda->Draw();
    pda->SetInRTPass(false);
    if (pda->NeedCursor())
        GetUICursor().RenderToPdaScreen();
    UI().RenderFont();
    pda->MarkRasterizedToRT();
    return true;
}

extern bool bShowPauseString;
//отрисовка элементов интерфейса
void CHUDManager::RenderUI()
{
    const Prof::Zone zone("windows: draw");
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return;

    if (!b_online)
        return;

    if (true /*|| psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT)*/)
    {
        HitMarker.Render();
        m_damageIndicator.Render();
        if (pUIGame)
            pUIGame->Render();
        if (MainMenu())
            MainMenu()->SaveIndicator().Render();

        // pda3d_dbg 2: blit $user$ui fullscreen over the frame - a pixel-for-pixel view of
        // what the PDA screen material will sample. Lazy static widget, debug-only cost.
        if (g_pda3d_dbg > 1)
        {
            if (!m_pda_rt_dbg)
            {
                m_pda_rt_dbg = xr_new<CUIStatic>("pda3d_rt_dbg");
                m_pda_rt_dbg->InitTexture("$user$ui");
                m_pda_rt_dbg->SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
                m_pda_rt_dbg->SetTextureRect(Frect().set(0.f, 0.f, float(Device.dwWidth), float(Device.dwHeight)));
                m_pda_rt_dbg->SetAutoDelete(false);
            }
            m_pda_rt_dbg->Update();
            m_pda_rt_dbg->Draw();
        }

        UI().RenderFont();
    }

    m_pHUDTarget->Render();

    if (Device.Paused() && bShowPauseString)
    {
        CGameFont* pFont = UI().Font().pFontGraffiti50Russian;
        pFont->SetColor(0x80FF0000);
        const shared_str _str = StringTable().translate("st_game_paused");

        Fvector2 _pos;
        _pos.set(UI_BASE_WIDTH / 2.0f, UI_BASE_HEIGHT / 2.0f);
        UI().ClientToScreenScaled(_pos);
        pFont->SetAligment(CGameFont::alCenter);
        pFont->Out(_pos.x, _pos.y, _str.c_str());
        pFont->OnRender();
    }
}

void CHUDManager::OnEvent(EVENT E, u64 P1, u64 P2) {}
collide::rq_result CHUDManager::GetCurrentRayQuery() const
{
    const CActor* const player = Actor();
    return player ? player->focus().Ray() : collide::rq_result{nullptr, 0.f, -1};
}

void CHUDManager::SetCrosshairDisp(float dispf, float disps)
{
    m_pHUDTarget->GetHUDCrosshair().SetDispersion(psHUD_Flags.test(HUD_CROSSHAIR_DYNAMIC) ? dispf : disps);
}

#ifdef DEBUG
void CHUDManager::SetFirstBulletCrosshairDisp(float fbdispf)
{
    m_pHUDTarget->GetHUDCrosshair().SetFirstBulletDispertion(fbdispf);
}
#endif

void CHUDManager::ShowCrosshair(bool show) { m_pHUDTarget->ShowCrosshair(show); }
void CHUDManager::HitMarked(const Fvector& dir)
{
    HitMarker.Hit(dir);
}

bool CHUDManager::AddGrenade_ForMark(CGrenade* grn) { return HitMarker.AddGrenade_ForMark(grn); }
void CHUDManager::Update_GrenadeView(Fvector& pos_actor) { HitMarker.Update_GrenadeView(pos_actor); }
void CHUDManager::SetHitmarkType(LPCSTR tex_name) { HitMarker.InitShader(tex_name); }
void CHUDManager::SetGrenadeMarkType(LPCSTR tex_name) { HitMarker.InitShader_Grenade(tex_name); }
// ------------------------------------------------------------------------------------

void CHUDManager::Load()
{
    if (pUIGame)
        return;
    pUIGame = Game().createGameUI();
    // The level may have the input already: what tells the interface so ran before there was one.
    pUIGame->MarkForemost(pInput && pInput->CurrentIR() == &Level());
}

void CHUDManager::OnUIReset()
{
    // The debug blit widget holds a shader on $user$ui - rebuild it lazily after a reset.
    xr_delete(m_pda_rt_dbg);

    if (!pUIGame)
        return;

    pUIGame->HideShownDialogs();

    pUIGame->UnLoad();
    pUIGame->Load();

    pUIGame->OnConnected();
}

void CHUDManager::OnDisconnected()
{
    b_online = false;
}

void CHUDManager::OnConnected()
{
    b_online = true;
}

void CHUDManager::UpdateGameUI()
{
    if (b_online && pUIGame)
        pUIGame->OnFrame();
}

CDialogHolder* CurrentDialogHolder()
{
    if (MainMenu()->IsActive())
        return MainMenu();
    else
        return HUD().GetGameUI();
}

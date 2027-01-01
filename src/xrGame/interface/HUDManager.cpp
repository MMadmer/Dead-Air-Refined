#include "StdAfx.h"
#include "interface/HUDManager.h"
#include "xrCore/Prof.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_input.h"
#include "interface/MainMenu.h"
#include "xrInterface/Views/Hud/UISaveIndicator.h"
#include "interface/GameUI.h"
#include "interface/PhotoMode.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/Cursor/UICursor.h"
#include "object/game_cl_base.h"
#include "player/da_pda3d.h"
#include "item/player_hud.h"
#include "object/seats/Seat.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrUICore/Static/UIStatic.h"
#include "base/actor_defs.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "player/InteractionFocus.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/Windows/UIWindow.h"

extern CGameUI* CurrentGameUI() { return HUD().GetGameUI(); }

//--------------------------------------------------------------------
CHUDManager::CHUDManager()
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
    xr_delete(m_pda_rt_dbg);
}

//--------------------------------------------------------------------
void CHUDManager::OnFrame()
{
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return;

    if (!b_online)
        return;

    da_pda3d::update();
    if (CUIPdaWnd* pda = pUIGame ? pUIGame->GetPdaMenuPtr() : nullptr)
        pda->SetOnDevice(da_pda3d::want_rt());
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
    m_hands_among_things = A && A->HandsHoldOn();
    if (const CActor::Sitter* const sitter = A ? A->SitsFor() : nullptr)
    {
        A->update_shadow_caster(sitter->Casts());
        if (sitter->Seen())
        {
            for (const ScenePart& part : A->shadow_parts())
                m_body_parts.add(*part.owner, part.visual, part.xform, part.flags);
        }
        return;
    }
    if (A)
    {
        // The legs mesh stays off while a script owns the camera (the ledge climb): the camera leaves
        // the head, so the body would hang in the frame. The world
        // shadow comes from the separate caster (update_shadow_caster) and keeps going - a shadow that
        // is there beats a shadow that is right.
        if (pUIGame && A->g_Alive() && A->active_cam() == eacFirstEye && !(A->MovingState() & mcClimb) &&
            !A->script_cam())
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

// The cursor is the device's; the main menu over the game has it for itself.
static bool points_at(const CUIPdaWnd& pda)
{
    return da_pda3d::ui_focused() && pda.NeedCursor() && !(MainMenu() && MainMenu()->IsActive());
}

bool CHUDManager::RenderPdaScreenUIQuery()
{
    CUIPdaWnd* pda = pda_for_rt(pUIGame, b_online);
    if (!pda)
        return false;
    // The texture keeps what was drawn into it: it is drawn again when the window changed or something over it did.
    const bool over = CUIComboBox::AnyOpen() || g_btnHint->Owner() || g_statHint->Owner();
    const bool pointed = points_at(*pda);
    const Fvector2 cursor = pointed ? GetUICursor().GetCursorPosition() : Fvector2{-1.f, -1.f};
    if (pointed)
        GetUICursor().StaysOnPdaScreen();
    return m_pda_surface.Stale(*pda) || m_pda_look != UICanvas::Look() || m_pda_moves != CUIWindow::Motions() ||
        !m_pda_cursor.similar(cursor) || over || m_pda_over || g_pda3d_dbg > 0;
}

bool CHUDManager::RenderPdaScreenUI()
{
    CUIPdaWnd* pda = pda_for_rt(pUIGame, b_online);
    if (!pda)
        return false;

    const UINarrowCanvas canvas(pda->Narrow());
    // The fonts are flushed while the texture is bound: a letter left in the queue would land on the frame.
    m_pda_surface.Show(*pda);
    const bool pointed = points_at(*pda);
    if (pointed)
        GetUICursor().RenderToPdaScreen();
    UI().RenderFont();

    m_pda_look = UICanvas::Look();
    m_pda_moves = CUIWindow::Motions();
    m_pda_cursor = pointed ? GetUICursor().GetCursorPosition() : Fvector2{-1.f, -1.f};
    m_pda_over = CUIComboBox::AnyOpen() || g_btnHint->Owner() || g_statHint->Owner();
    return true;
}

//отрисовка элементов интерфейса
void CHUDManager::RenderUI()
{
    const Prof::Zone zone("windows: draw");
    if (!psHUD_Flags.is(HUD_DRAW_RT2))
        return;

    if (!b_online)
        return;

    if (MainMenu() && MainMenu()->TakesCleanFrame())
        return;

    if (true /*|| psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT)*/)
    {
        if (pUIGame)
            pUIGame->Render();
        if (MainMenu() && !PhotoMode::Opened())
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
            m_pda_rt_dbg->Paint();
        }

        UI().RenderFont();
    }
}

void CHUDManager::OnEvent(EVENT E, u64 P1, u64 P2) {}
collide::rq_result CHUDManager::GetCurrentRayQuery() const
{
    const CActor* const player = Actor();
    return player ? player->focus().Ray() : collide::rq_result{nullptr, 0.f, -1};
}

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

// The only frame of the game's windows: the level may stand still under the main menu, they do not.
void CHUDManager::UpdateGameUI()
{
    if (!b_online || !pUIGame)
        return;
    const Prof::Zone zone("windows");
    pUIGame->OnFrame();
}

CDialogHolder* CurrentDialogHolder()
{
    if (MainMenu()->IsActive())
        return MainMenu();
    else
        return HUD().GetGameUI();
}

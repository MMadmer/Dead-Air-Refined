#include "pch_script.h"
#include "GameUI.h"
#include "Level.h"
#include "ui/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"
#include "Common/object_broker.h"

#include "InventoryOwner.h"
#include "da_pda3d.h"
#include "ui/UIActorMenu.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIMessagesWindow.h"
#include "Actor.h"
#include "Inventory.h"
#include "hazard_sense.h"
#include "game_cl_base.h"
#include "ai_space.h"

#include "ui/UICellItem.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "ActorCondition.h"
#include "xrEngine/XR_IOConsole.h"
#include "GametaskManager.h"
#include "GameTask.h"
#include "ui/UIDebugMenuWnd.h"
#include "ui/UIWeaponWheel.h"
#include "ui/UITalkWnd.h"
#include "xrUICore/MessageBox/UIMessageBox.h"

// Show the inventory the moment the key is pressed rather than when the backpack scene has
// finished playing. The scene still plays either way, only the waiting for it goes away. Read
// by the backpack script; the engine keeps it so the options screen persists it in user.ltx
// like every other switch. Off by default - the wait is the point of the scene.
int g_dar_instant_inventory = 0;

struct predicate_find_stat
{
    const char* id;
    predicate_find_stat(const char* id) { this->id = id; }
    bool operator()(StaticDrawableWrapper* s) { return s->m_name == id; }
};

CGameUI::CGameUI()
{
    MsgConfig = nullptr;
    ActorMenu = nullptr;
    PdaMenu = nullptr;
    Window = nullptr;
    UIMainIngameWnd = nullptr;
    m_pMessagesWnd = nullptr;
    ShowGameIndicators(true);
    ShowCrosshair(true);

    InventoryUtilities::CreateShaders();

    // A load on the same level keeps this UI and restarts the script engine, whose state owns the script windows.
    class CScriptResetCb : public CEventNotifierCallbackWithCid
    {
        CGameUI* m_game_ui;

    public:
        CScriptResetCb(CID cid, CGameUI* game_ui) : CEventNotifierCallbackWithCid(cid), m_game_ui(game_ui) {}
        void ProcessEvent() override { m_game_ui->StopScriptDialogs(); }
    };

    TalkMenu = xr_new<CUITalkWnd>();
    UIChangeLevelWnd = xr_new<CChangeLevelWnd>();

    m_script_reset_cid = ai().template Subscribe<CScriptResetCb>(CAI_Space::EVENT_SCRIPT_ENGINE_RESET, this);
}

bool g_b_ClearGameCaptions = false;

CGameUI::~CGameUI()
{
    xr_delete(DebugMenu);
    delete_data(TalkMenu);
    delete_data(UIChangeLevelWnd);
    CloseTimeDilator();

    ai().Unsubscribe(m_script_reset_cid, CAI_Space::EVENT_SCRIPT_ENGINE_RESET);
    InventoryUtilities::DestroyShaders();

    delete_data(CustomStatics);
    g_b_ClearGameCaptions = false;
}

void CGameUI::OnUIReset()
{
    InventoryUtilities::DestroyShaders();
    InventoryUtilities::CreateShaders();
    ReinitDialogs();
}

void CGameUI::net_Relcase(IGameObject* object)
{
    if (TalkMenu)
        TalkMenu->net_Relcase(object);
    if (ActorMenu)
        ActorMenu->net_Relcase(object);
}

void CGameUI::OnFrame()
{
    CDialogHolder::OnFrame();
    if (Wheel)
        Wheel->Update();
    for (auto item : CustomStatics)
        item->Update();
    auto comparer = [](
        const StaticDrawableWrapper* s1, const StaticDrawableWrapper* s2) { return s1->IsActual() > s2->IsActual(); };
    std::sort(CustomStatics.begin(), CustomStatics.end(), comparer);
    while (!CustomStatics.empty() && !CustomStatics.back()->IsActual())
    {
        delete_data(CustomStatics.back());
        CustomStatics.pop_back();
    }
    if (g_b_ClearGameCaptions)
    {
        delete_data(CustomStatics);
        g_b_ClearGameCaptions = false;
    }
    Window->Update();
    // update windows
    if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
        UIMainIngameWnd->Update();
    m_pMessagesWnd->Update();

    if (Device.Paused())
        return;

    if (m_game_objective)
    {
        bool keyPressed = false;
        ForAllActionKeys(kSCORES, [&](size_t /*keyboard_index*/, int key)
        {
            if (pInput->iGetAsyncKeyState(key))
            {
                keyPressed = true;
                return true;
            }
            return false;
        });

        if (!keyPressed)
        {
            RemoveCustomStatic("main_task");
            RemoveCustomStatic("secondary_task");
            m_game_objective = nullptr;
        }
    }
}

void CGameUI::Render()
{
    for (StaticDrawableWrapper* item : CustomStatics)
        item->Draw();
    Window->Draw();
    CEntity* pEntity = smart_cast<CEntity*>(Level().CurrentEntity());
    if (pEntity)
    {
        CActor* pActor = smart_cast<CActor*>(pEntity);
        if (pActor && pActor->HUDview() && pActor->g_Alive() &&
            psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        {
            CInventory& inventory = pActor->inventory();
            u16 lastSlot = inventory.LastSlot();
            for (u16 slot = inventory.FirstSlot(); slot <= lastSlot; slot++)
            {
                CInventoryItem* item = inventory.ItemFromSlot(slot);
                if (item && item->render_item_ui_query())
                    item->render_item_ui();
            }
        }
        if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
            UIMainIngameWnd->Draw();
    }
    m_pMessagesWnd->Draw();
    if (Wheel)
        Wheel->Draw();
    DoRenderDialogs();
}

StaticDrawableWrapper* CGameUI::AddCustomStatic(const char* id, bool singleInstance, float ttlDefault /*= -1.0f*/)
{
    if (singleInstance)
    {
        const auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
        if (it != CustomStatics.end())
            return *it;
    }

    CustomStatics.push_back(xr_new<StaticDrawableWrapper>());
    StaticDrawableWrapper* sss = CustomStatics.back();
    sss->m_static = xr_new<CUIStatic>(id);
    sss->m_name = id;
    CUIXmlInit::InitStatic(*MsgConfig, id, 0, sss->m_static);
    float ttl = MsgConfig->ReadAttribFlt(id, 0, "ttl", ttlDefault);
    if (ttl > 0.0f)
        sss->m_endTime = Device.fTimeGlobal + ttl;
    return sss;
}

StaticDrawableWrapper* CGameUI::GetCustomStatic(const char* id)
{
    auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
    if (it != CustomStatics.end())
        return *it;
    return nullptr;
}

void CGameUI::RemoveCustomStatic(const char* id)
{
    auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
    if (it != CustomStatics.end())
    {
        delete_data(*it);
        CustomStatics.erase(it);
    }
}

void CGameUI::OnInventoryAction(PIItem item, u16 actionType)
{
    if (ActorMenu->IsShown())
        ActorMenu->OnInventoryAction(item, actionType);
}

#include "ui/UIGameTutorial.h"
// XXX nitrocaster: move to appropriate header
extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

bool CGameUI::ShowActorMenu()
{
    if (ActorMenu->IsShown())
    {
        ActorMenu->HideDialog();
    }
    else
    {
        HidePdaMenu();
        auto actor = smart_cast<CInventoryOwner*>(Level().CurrentViewEntity());
        VERIFY(actor);
        ActorMenu->SetActor(actor);
        ActorMenu->SetMenuMode(mmInventory);
        ActorMenu->ShowDialog(true);
    }
    return true;
}

void CGameUI::HideActorMenu()
{
    if (ActorMenu->IsShown())
        ActorMenu->HideDialog();
}

//Alundaio:
void CGameUI::UpdateActorMenu()
{
    if (ActorMenu->IsShown())
    {
        ActorMenu->UpdateActor();
        ActorMenu->RefreshCurrentItemCell();
    }
}

CScriptGameObject* CGameUI::CurrentItemAtCell()
{
    CUICellItem* itm = ActorMenu->CurrentItem();
    if (!itm->m_pData)
        return nullptr;

    PIItem IItm = static_cast<PIItem>(itm->m_pData);
    if (!IItm)
        return nullptr;

    CGameObject* GO = smart_cast<CGameObject*>(IItm);

    if (GO)
        return GO->lua_game_object();

    return nullptr;
}
//-Alundaio

void CGameUI::HideMessagesWindow()
{
    if (m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(false);
}

void CGameUI::ShowMessagesWindow()
{
    if (!m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(true);
}

bool CGameUI::ShowPdaMenu()
{
    // 3D PDA: the toggle raises/holsters the device in hands instead of flipping a
    // fullscreen dialog. Every entry point funnels here (the Lua itms_manager key included),
    // and the 2D path below stays intact as the capability fallback - script missing,
    // config missing, model missing, all land back on the old dialog.
    if (da_pda3d::available())
    {
        // Window-led 3D mode: the toggle acts on the window (shown -> lower from the face
        // or hide; hidden -> show), and the ownership watch walks the device after it.
        if (!da_pda3d::window_shown())
            HideActorMenu();
        da_pda3d::toggle();
        return da_pda3d::window_shown();
    }
    if (PdaMenu->IsShown())
    {
        PdaMenu->HideDialog();
        return false;
    }
    HideActorMenu();
    PdaMenu->ShowDialog(true);
    return true;
}

void CGameUI::HidePdaMenu()
{
    if (da_pda3d::available() && (da_pda3d::window_shown() || da_pda3d::presenter_active()))
    {
        da_pda3d::hide_window();
        return;
    }
    if (PdaMenu->IsShown())
        PdaMenu->HideDialog();
}

void CGameUI::UnLoad()
{
    xr_delete(MsgConfig);
    xr_delete(ActorMenu);
    xr_delete(PdaMenu);
    xr_delete(Window);
    xr_delete(UIMainIngameWnd);
    xr_delete(m_pMessagesWnd);
    xr_delete(Wheel);
}

void CGameUI::Load()
{
    if (!g_pGameLevel)
        return;

    R_ASSERT(!MsgConfig);
    MsgConfig = xr_new<CUIXml>();
    MsgConfig->Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_custom_msgs.xml");
    R_ASSERT(!ActorMenu);
    ActorMenu = xr_new<CUIActorMenu>();
    R_ASSERT(!PdaMenu);
    PdaMenu = xr_new<CUIPdaWnd>();
    R_ASSERT(!Window);
    Window = xr_new<CUIWindow>("Window");
    R_ASSERT(!UIMainIngameWnd);
    UIMainIngameWnd = xr_new<CUIMainIngameWnd>();
    UIMainIngameWnd->Init();
    R_ASSERT(!m_pMessagesWnd);
    m_pMessagesWnd = xr_new<CUIMessagesWindow>();
    R_ASSERT(!Wheel);
    Wheel = xr_new<CUIWeaponWheel>();
}

void CGameUI::OnConnected()
{
    if (!g_pGameLevel)
        return;
    if (!UIMainIngameWnd)
        Load();
    UIMainIngameWnd->OnConnected();
}

void CGameUI::CommonMessageOut(LPCSTR text) { m_pMessagesWnd->AddLogMessage(text); }
void CGameUI::UpdatePda() { GetPdaMenu().UpdatePda(); }
void CGameUI::update_fake_indicators(u8 type, float power)
{
    if (CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity()))
        actor->hazards().SetByScript(*actor, ALife::EInfluenceType(type), power);
}

void CGameUI::enable_fake_indicators(bool enable)
{
    if (CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity()))
        actor->hazards().PutScriptsInCharge(enable);
}

bool CGameUI::FillDebugTree(const CUIDebugState& debugState)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;

    const bool open = ImGui::TreeNodeEx(this, flags, "Game UI (%s)", CGameUI::GetDebugType());
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (open)
    {
        CDialogHolder::FillDebugTree(debugState);
        Window->FillDebugTree(debugState);
        ActorMenu->FillDebugTree(debugState);
        PdaMenu->FillDebugTree(debugState);
        UIMainIngameWnd->FillDebugTree(debugState);
        m_pMessagesWnd->FillDebugTree(debugState);
        TalkMenu->FillDebugTree(debugState);
        UIChangeLevelWnd->FillDebugTree(debugState);
        for (const auto& custom_static : CustomStatics)
        {
            if (custom_static)
                custom_static->wnd()->FillDebugTree(debugState);
        }
        ImGui::TreePop();
    }

    return open;
}

void CGameUI::FillDebugInfo()
{
    CDialogHolder::FillDebugInfo();

    if (ImGui::CollapsingHeader(CGameUI::GetDebugType()))
    {
        ImGui::Checkbox("Show game indicators", &showGameIndicators);
    }
}

StaticDrawableWrapper::StaticDrawableWrapper()
{
    m_static = nullptr;
    m_endTime = -1.0f;
}

void StaticDrawableWrapper::destroy() { delete_data(m_static); }
bool StaticDrawableWrapper::IsActual() const
{
    if (m_endTime < 0)
        return true;
    return Device.fTimeGlobal < m_endTime;
}

void StaticDrawableWrapper::SetText(const char* text)
{
    m_static->Show(text != nullptr);
    if (text)
    {
        m_static->TextItemControl()->SetTextST(text);
        m_static->ResetColorAnimation();
    }
}

void StaticDrawableWrapper::Draw()
{
    if (m_static->IsShown())
        m_static->Draw();
}

void StaticDrawableWrapper::Update()
{
    if (IsActual() && m_static->IsShown())
        m_static->Update();
}

void CGameUI::HideShownDialogs()
{
    HideActorMenu();
    HidePdaMenu();
    if (DebugMenu && DebugMenu->IsShown())
        DebugMenu->HideDialog();
    CUIDialogWnd* mir = TopInputReceiver();
    if (mir && mir == TalkMenu)
    {
        mir->HideDialog();
    }
}

void CGameUI::ReinitDialogs()
{
    // the UI is rebuilt (a resolution change): the menu is made again on its next opening
    if (DebugMenu && DebugMenu->IsShown())
        DebugMenu->HideDialog();
    xr_delete(DebugMenu);
    delete_data(TalkMenu);
    TalkMenu = xr_new<CUITalkWnd>();
    delete_data(UIChangeLevelWnd);
    UIChangeLevelWnd = xr_new<CChangeLevelWnd>();
}

bool CGameUI::IR_UIOnKeyboardPress(int dik)
{
    if (CDialogHolder::IR_UIOnKeyboardPress(dik))
        return true;

    if (Device.Paused())
        return false;

    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(Level().CurrentEntity());
    if (!pInvOwner)
        return false;
    CEntityAlive* EA = smart_cast<CEntityAlive*>(Level().CurrentEntity());
    if (!EA || !EA->g_Alive())
        return false;

    CActor* pActor = smart_cast<CActor*>(pInvOwner);
    if (!pActor)
        return false;

    if (!pActor->g_Alive())
        return false;

    switch (GetBindedAction(dik))
    {
    case kDEBUG_MENU:
    {
        if (CUIDebugMenuWnd::Enabled())
            CUIDebugMenuWnd::Toggle();
        break;
    }
    case kMAP:
    {
        if (!pActor->inventory_disabled())
        {
            PdaMenu->Show_MapWnd(true);
            ShowPdaMenu();
        }
        break;
    }
    case kINVENTORY:
    {
        if (!pActor->inventory_disabled())
        {
            // The backpack scene plays BEFORE the window opens: the script answers false, plays
            // and opens the menu itself through get_hud():ShowActorMenu(), which does not come
            // back here. With dar_instant_inventory the script answers true instead and the
            // window opens at once while the scene runs behind it. Asked on opening only -
            // ShowActorMenu toggles, and asking on closing would keep the menu open for the
            // length of a scene.
            bool allow = true;
            if (ActorMenu && !ActorMenu->IsShown())
            {
                luabind::functor<bool> before;
                if (GEnv.ScriptEngine->functor("_G.da_before_inventory", before))
                    allow = before();
            }
            if (allow)
                ShowActorMenu();
        }

        break;
    }
    case kSCORES:
    {
        if (!pActor->inventory_disabled())
        {
            m_game_objective = AddCustomStatic("main_task", true);
            CGameTask* t1 = Level().GameTaskManager().ActiveTask(eTaskTypeStoryline);
            CGameTask* t2 = Level().GameTaskManager().ActiveTask(eTaskTypeAdditional);

            if (t1 && t2)
            {
                m_game_objective->m_static->SetTextST(t1->m_Title.c_str());
                StaticDrawableWrapper* sm2 = AddCustomStatic("secondary_task", true);
                sm2->m_static->SetTextST(t2->m_Title.c_str());
            }
            else
            {
                if (t1 || t2)
                {
                    CGameTask* t = (t1) ? t1 : t2;
                    m_game_objective->m_static->SetTextST(t->m_Title.c_str());
                    StaticDrawableWrapper* sm2 = AddCustomStatic("secondary_task", true);
                    sm2->m_static->TextItemControl()->SetTextST(t->m_Description.c_str());
                }
                else
                {
                    m_game_objective->m_static->TextItemControl()->SetTextST("st_no_active_task");
                }
            }
        }
        break;
    }
    } // switch (GetBindedAction(dik))

    return false;
}

void CGameUI::StartTrade(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner)
{

    ActorMenu->SetActor(pActorInv);
    ActorMenu->SetPartner(pOtherOwner);

    // The backpack scene is started from CUIActorMenu::InitTradeMode, which is the one place
    // every route into trade passes through - this one and CScriptGameObject::StartTrade,
    // which is the route the game's own dialogs take.
    ActorMenu->SetMenuMode(mmTrade);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartUpgrade(CInventoryOwner* pActorInv, CInventoryOwner* pMech)
{

    ActorMenu->SetActor(pActorInv);
    ActorMenu->SetPartner(pMech);

    ActorMenu->SetMenuMode(mmUpgrade);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartTalk(bool disable_break)
{
    RemoveCustomStatic("main_task");
    RemoveCustomStatic("secondary_task");

    TalkMenu->b_disable_break = disable_break;
    TalkMenu->ShowDialog(true);
}

void CGameUI::StartCarBody(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner) // Deadbody search
{
    if (TopInputReceiver())
        return;

    ActorMenu->SetActor(pActorInv);
    ActorMenu->SetPartner(pOtherOwner);

    ActorMenu->SetMenuMode(mmDeadBodySearch);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartCarBody(CInventoryOwner* pActorInv, CInventoryBox* pBox) // Deadbody search
{
    if (TopInputReceiver())
        return;

    ActorMenu->SetActor(pActorInv);
    ActorMenu->SetInvBox(pBox);
    VERIFY(pBox);

    ActorMenu->SetMenuMode(mmDeadBodySearch);
    ActorMenu->ShowDialog(true);
}

extern bool bShowPauseString;
void CGameUI::ChangeLevel(GameGraph::_GRAPH_ID game_vert_id, u32 level_vert_id, Fvector pos, Fvector ang,
    Fvector pos2, Fvector ang2, bool b_use_position_cancel, const shared_str& message_str, bool b_allow_change_level)
{
    if (TopInputReceiver() != UIChangeLevelWnd)
    {
        UIChangeLevelWnd->m_game_vertex_id = game_vert_id;
        UIChangeLevelWnd->m_level_vertex_id = level_vert_id;
        UIChangeLevelWnd->m_position = pos;
        UIChangeLevelWnd->m_angles = ang;
        UIChangeLevelWnd->m_position_cancel = pos2;
        UIChangeLevelWnd->m_angles_cancel = ang2;
        UIChangeLevelWnd->m_b_position_cancel = b_use_position_cancel;
        UIChangeLevelWnd->m_b_allow_change_level = b_allow_change_level;
        UIChangeLevelWnd->m_message_str = message_str;

        UIChangeLevelWnd->ShowDialog(true);
    }
}

void CGameUI::StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    // 3D PDA: EVERY entry point that opens the fullscreen PDA dialog funnels through here -
    // ShowPdaMenu, tutorials, and direct StartDialog calls. All become the one WINDOW
    // toggle: show / lower from the face / hide; the ownership watch raises and holsters
    // the device to match the window. With the window already up this MUST return (never
    // reach CDialogHolder::StartDialog - StartMenu asserts on a shown window; that was the
    // P-then-M breakage). Our own focused stage never lands here (it uses FocusHeldDialog);
    // an unavailable feature falls through to the plain 2D dialog.
    if (pDialog == PdaMenu && da_pda3d::available())
    {
        da_pda3d::toggle();
        return;
    }

    CDialogHolder::StartDialog(pDialog, bDoHideIndicators);

    if (pDialog == ActorMenu && ActorMenu->GetMenuMode() == mmInventory)
        TimeDilator()->SetCurrentMode(UITimeDilator::Inventory);
    else if (pDialog == PdaMenu)
        TimeDilator()->SetCurrentMode(UITimeDilator::Pda);
}

void CGameUI::StopDialog(CUIDialogWnd* pDialog)
{
    CDialogHolder::StopDialog(pDialog);

    if (pDialog == ActorMenu || pDialog == PdaMenu)
        TimeDilator()->SetCurrentMode(UITimeDilator::None);
}

CChangeLevelWnd::CChangeLevelWnd() : CUIDialogWnd(CChangeLevelWnd::GetDebugType())
{
    m_messageBox = xr_new<CUIMessageBox>();
    m_messageBox->SetAutoDelete(true);
    AttachChild(m_messageBox);
}

void CChangeLevelWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    if (pWnd == m_messageBox)
    {
        if (msg == MESSAGE_BOX_YES_CLICKED)
        {
            OnOk();
        }
        else if (msg == MESSAGE_BOX_NO_CLICKED || msg == MESSAGE_BOX_OK_CLICKED)
        {
            OnCancel();
        }
    }
    else
        inherited::SendMessage(pWnd, msg, pData);
}

void CChangeLevelWnd::OnOk()
{
    HideDialog();
    NET_Packet p;
    p.w_begin(M_CHANGE_LEVEL);
    p.w(&m_game_vertex_id, sizeof(m_game_vertex_id));
    p.w(&m_level_vertex_id, sizeof(m_level_vertex_id));
    p.w_vec3(m_position);
    p.w_vec3(m_angles);

    Level().Send(p);
}

void CChangeLevelWnd::OnCancel()
{
    HideDialog();
    if (m_b_position_cancel)
        Actor()->MoveActor(m_position_cancel, m_angles_cancel);
}

bool CChangeLevelWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (keyboard_action == WINDOW_KEY_PRESSED)
    {
        if (IsBinded(kQUIT, dik))
            OnCancel();
        // The same window is shown for a forbidden transition with other text and no Yes button,
        // hence the gate.
        else if (m_b_allow_change_level && (dik == SDL_SCANCODE_SPACE || dik == SDL_SCANCODE_RETURN || dik == SDL_SCANCODE_KP_ENTER))
            OnOk();
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

bool g_block_pause = false;

// Morrey: Не инициализировалась форма, поскольку виртуальная функция отличалась набором аргуметов
void CChangeLevelWnd::Show(bool status)
{
    inherited::Show(status);
    if (status)
    {
        m_messageBox->InitMessageBox(
            m_b_allow_change_level ? "message_box_change_level" : "message_box_change_level_disabled");
        SetWndPos(m_messageBox->GetWndPos());
        m_messageBox->SetWndPos(Fvector2().set(0.0f, 0.0f));
        SetWndSize(m_messageBox->GetWndSize());

        m_messageBox->SetText(m_message_str.c_str());

        g_block_pause = true;
        Device.Pause(TRUE, TRUE, TRUE, "CChangeLevelWnd_show");
        bShowPauseString = false;
    }
    else
    {
        g_block_pause = false;
        Device.Pause(FALSE, TRUE, TRUE, "CChangeLevelWnd_hide");
    }
}

void CChangeLevelWnd::ShowDialog(bool bDoHideIndicators)
{
    m_messageBox->InitMessageBox(m_b_allow_change_level
        ? "message_box_change_level"
        : "message_box_change_level_disabled");

    SetWndPos(m_messageBox->GetWndPos());
    m_messageBox->SetWndPos(Fvector2().set(0.0f, 0.0f));
    SetWndSize(m_messageBox->GetWndSize());

    m_messageBox->SetText(m_message_str.c_str());

    g_block_pause = true;
    Device.Pause(TRUE, TRUE, TRUE, "CChangeLevelWnd_show");
    bShowPauseString = false;
    inherited::ShowDialog(bDoHideIndicators);
}

void CChangeLevelWnd::HideDialog()
{
    g_block_pause = false;
    Device.Pause(FALSE, TRUE, TRUE, "CChangeLevelWnd_hide");
    inherited::HideDialog();
}

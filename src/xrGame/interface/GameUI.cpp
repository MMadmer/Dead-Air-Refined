#include "pch_script.h"
#include "interface/GameUI.h"
#include "interface/window_events.h"
#include "interface/sources/Sources.h"
#include "xrInterface/Model/Hud.h"
#include "object/Level.h"
#include "xrInterface/Model/Talk.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrUICore/Static/UIStatic.h"
#include "Common/object_broker.h"

#include "item/InventoryOwner.h"
#include "item/InventoryBox.h"
#include "player/da_pda3d.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Hud/UIDangers.h"
#include "xrInterface/Views/Hud/UIHudAim.h"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"
#include "xrInterface/Views/Hud/UIMessagesWindow.h"
#include "xrInterface/Views/Hud/UINotice.h"
#include "player/Actor.h"
#include "item/Inventory.h"
#include "player/hazard_sense.h"
#include "base/ai_space.h"

#include "xrScriptEngine/script_engine.hpp"
#include "xrEngine/Accessibility.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrInterface/Views/Debug/UIDebugMenuWnd.h"
#include "interface/PhotoMode.h"
#include "xrPhoto/Session.h"
#include "xrInterface/Views/Lessons/UILessonCard.h"
#include "xrInterface/Views/Hud/UIWeaponWheel.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"
#include "xrUICore/MessageBox/UIMessageBox.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "object/script_game_object.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/UITimeDilator.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/ui_debug.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

// Show the inventory the moment the key is pressed rather than when the backpack scene has
// finished playing. The scene still plays either way, only the waiting for it goes away. Read
// by the backpack script; the engine keeps it so the options screen persists it in user.ltx
// like every other switch. Off by default - the wait is the point of the scene.
int g_dar_instant_inventory = 0;

namespace
{
struct Answers
{
    float shown;
    void Read(const Tuning::Section& in) { in(shown, "shown"); }
};
const Tuning::Table<Answers> g_answers{"engine_hud_answers"};
} // namespace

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
    sources::attach();

    // A load on the same level keeps this UI and restarts the script engine, whose state owns the script windows.
    class CScriptResetCb : public CEventNotifierCallbackWithCid
    {
        CGameUI* m_game_ui;

    public:
        CScriptResetCb(CID cid, CGameUI* game_ui) : CEventNotifierCallbackWithCid(cid), m_game_ui(game_ui) {}
        void ProcessEvent() override
        {
            m_game_ui->StopScriptDialogs();
            sources::forget_scripts();
        }
    };

    TalkMenu = xr_new<CUITalkWnd>();
    UIChangeLevelWnd = xr_new<CChangeLevelWnd>();

    m_script_reset_cid = ai().template Subscribe<CScriptResetCb>(CAI_Space::EVENT_SCRIPT_ENGINE_RESET, this);
}

bool g_b_ClearGameCaptions = false;

CGameUI::~CGameUI()
{
    PhotoMode::Drop();
    xr_delete(DebugMenu);
    delete_data(TalkMenu);
    delete_data(UIChangeLevelWnd);
    TimeDilator()->Rest();

    ai().Unsubscribe(m_script_reset_cid, CAI_Space::EVENT_SCRIPT_ENGINE_RESET);
    InventoryUtilities::DestroyShaders();
    sources::detach();

    delete_data(CustomStatics);
    g_b_ClearGameCaptions = false;
}

void CGameUI::OnUIReset()
{
    PhotoMode::Drop();
    InventoryUtilities::DestroyShaders();
    InventoryUtilities::CreateShaders();
    ReinitDialogs();
}


namespace
{
// The player's scale of the pieces of the HUD, each about its own place; what covers the whole screen only holds them.
void scale_pieces(CUIWindow& hud, int depth = 1)
{
    for (CUIWindow* piece : hud.GetChildWndList())
    {
        if (g_ui_scale == 100 && piece->Scale() == 1.f && piece->GetChildWndList().empty())
            continue;
        Frect rect;
        piece->GetAbsoluteRect(rect);
        if (rect.width() >= UI_BASE_WIDTH - 1.f && rect.height() >= UI_BASE_HEIGHT - 1.f)
        {
            if (depth)
                scale_pieces(*piece, depth - 1);
        }
        else
            piece->SetScale(UICore::SpaceOf(rect));
    }
}
} // namespace

void CGameUI::OnFrame()
{
    CDialogHolder::OnFrame();
    TimeDilator()->Keep();
    if (Wheel)
    {
        Wheel->Update();
        const float share = Wheel->Share();
        TimeDilator()->HoldBack(UITimeDilator::Wheel, 1.f + (Wheel->Slowest() - 1.f) * share);
        if (share)
            g_pGamePersistent->AskBackdropBlur(Device.dwFrame, share);
    }
    if (LessonCard)
    {
        LessonCard->Update();
        scale_pieces(*LessonCard);
    }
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
    GatherScriptSigns();
    Window->Update();
    // update windows
    if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
    {
        UIMainIngameWnd->Update();
        scale_pieces(*UIMainIngameWnd);
    }
    Aim->Update();
    m_pMessagesWnd->Update();
    scale_pieces(*m_pMessagesWnd);
    Dangers->Update();

    if (Device.Paused())
        return;

    if (ui::hud().tasks_shown)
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
            ui::hud().tasks_shown = false;
    }
}

void CGameUI::Render()
{
    // Nothing of the game lies over the photo mode, and nothing at all over the picture it takes.
    if (const photo::Session* const session = PhotoMode::Session())
    {
        if (!session->Shooting())
            DoRenderDialogs();
        return;
    }
    for (StaticDrawableWrapper* item : CustomStatics)
        item->Draw();
    m_window_surface.Show(*Window);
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
        // the wheel has the screen to itself
        if (psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT) && !(Wheel && Wheel->Opened()))
        {
            if (GameIndicatorsShown())
                m_hud_surface.Show(*UIMainIngameWnd);
            if (g_accessibility.middle_dot || (psHUD_Flags.is(HUD_CROSSHAIR | HUD_CROSSHAIR_RT2) && CrosshairShown()))
                m_aim_surface.Show(*Aim);
        }
    }
    if (m_pMessagesWnd->IsShown())
        m_messages_surface.Show(*m_pMessagesWnd);
    // The quick slots and what the medicines do stay in sight during a talk and under a window of a script.
    const CUIDialogWnd* over = TopInputReceiver();
    if (!GameIndicatorsShown() && (TalkMenu->IsShown() ? !ui::talk().covered : over && over->OfScript()))
        UIMainIngameWnd->DrawMainIndicatorsForInventory();
    if (Wheel && Wheel->IsShown())
        m_wheel_surface.Show(*Wheel);
    if (LessonCard && LessonCard->IsShown() && psHUD_Flags.test(HUD_DRAW))
        m_lesson_surface.Show(*LessonCard);
    DoRenderDialogs();
    // What hits him is told over an open window as well.
    m_dangers_surface.Show(*Dangers);
}

void CGameUI::GatherScriptSigns()
{
    ui::Hud& hud = ui::hud();
    xr_vector<ui::HudScriptSign> signs;
    for (StaticDrawableWrapper* const item : CustomStatics)
    {
        const auto sign = ui::script_sign(item->m_static->GetStaticItem()->GivenPicture().c_str());
        item->m_among_effects = sign && std::ranges::find(hud.sign_looks, sign->name) != hud.sign_looks.end();
        if (item->m_among_effects && sign->degree && item->m_static->IsShown())
            signs.push_back(*sign);
    }
    hud.script_signs = std::move(signs);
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
    sss->m_static = CUINotice::Create(*MsgConfig, id);
    sss->m_name = id;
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

bool CGameUI::ShowAnswer(pcstr name)
{
    static constexpr std::string_view prefix = "answer_";
    string256 node;
    strconcat(node, prefix.data(), name);
    if (!MsgConfig || !MsgConfig->NavigateToNode(node))
        return false;
    std::erase_if(CustomStatics, [](StaticDrawableWrapper* item)
    {
        if (!std::string_view(item->m_name.c_str()).starts_with(prefix))
            return false;
        delete_data(item);
        return true;
    });
    AddCustomStatic(node, true, g_answers->shown);
    return true;
}

#include "xrInterface/Views/Lessons/UIGameTutorial.h"
// XXX nitrocaster: move to appropriate header
extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

static u16 number_of(CInventoryOwner* owner) { return owner ? owner->object_id() : ui::PersonView::Nobody; }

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
        ActorMenu->SetActor(number_of(actor));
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
    ui::inventory().Expire();
}

CScriptGameObject* CGameUI::CurrentItemAtCell()
{
    const u16 id = ActorMenu->CurrentId();
    CGameObject* object = id != ui::ItemView::NoObject ? smart_cast<CGameObject*>(Level().Objects.net_Find(id)) : nullptr;
    return object ? object->lua_game_object() : nullptr;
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
    if (!PdaMenu->IsShown())
        HideActorMenu();
    // On the device in the player's hands, where he sees them; the scripts' key comes here as well.
    if (da_pda3d::toggle())
        return da_pda3d::window_shown();
    PdaMenu->ShowOrHideDialog(true);
    return PdaMenu->IsShown();
}

void CGameUI::HidePdaMenu()
{
    if (PdaMenu->IsShown())
        PdaMenu->HideDialog();
}

// Made by the first grenade thrown (Missile.cpp).
extern CUIProgressShape* g_MissileForceShape;

void CGameUI::UnLoad()
{
    xr_delete(g_MissileForceShape);
    xr_delete(MsgConfig);
    xr_delete(ActorMenu);
    xr_delete(PdaMenu);
    xr_delete(Window);
    xr_delete(UIMainIngameWnd);
    xr_delete(Aim);
    xr_delete(m_pMessagesWnd);
    xr_delete(Dangers);
    xr_delete(Wheel);
    xr_delete(LessonCard);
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
    R_ASSERT(!Aim && !Dangers);
    Aim = xr_new<CUIHudAim>();
    Dangers = xr_new<CUIDangers>();
    R_ASSERT(!m_pMessagesWnd);
    m_pMessagesWnd = xr_new<CUIMessagesWindow>();
    R_ASSERT(!Wheel);
    Wheel = xr_new<CUIWeaponWheel>(ui::wheel());
    R_ASSERT(!LessonCard);
    LessonCard = xr_new<CUILessonCard>(ui::lessons());
}

void CGameUI::OnConnected()
{
    if (!g_pGameLevel)
        return;
    if (!UIMainIngameWnd)
        Load();
}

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

void StaticDrawableWrapper::Draw()
{
    if (m_static->IsShown() && !m_among_effects)
        m_surface.Show(*m_static);
}

void StaticDrawableWrapper::Update()
{
    if (IsActual() && m_static->IsShown())
        m_static->Update();
}

void CGameUI::LendEyes(u16 creature, bool lent)
{
    std::erase(m_lent_eyes, creature);
    if (lent)
        m_lent_eyes.push_back(creature);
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

void CGameUI::ToggleDebugMenu()
{
    if (DebugMenu && DebugMenu->IsShown())
    {
        DebugMenu->HideDialog();
        return;
    }
    if (!g_pGameLevel || !Actor())
        return;
    if (!DebugMenu)
    {
        DebugMenu = xr_new<CUIDebugMenuWnd>();
        if (!DebugMenu->Init())
        {
            xr_delete(DebugMenu);
            return;
        }
    }
    DebugMenu->ShowDialog(false);
}

void CGameUI::ReinitDialogs()
{
    // the UI is rebuilt (a resolution change): the menu is made again on its next opening
    if (DebugMenu && DebugMenu->IsShown())
        DebugMenu->HideDialog();
    xr_delete(DebugMenu);
    if (TalkMenu->IsShown())
        TalkMenu->HideDialog();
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
        if (g_dar_debug_menu)
            ToggleDebugMenu();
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
                allow = window_events::may_open_bag();
                luabind::functor<bool> before;
                if (allow && GEnv.ScriptEngine->functor("_G.da_before_inventory", before))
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
            ui::hud().tasks_shown = true;
        }
        break;
    }
    default: break;
    } // switch (GetBindedAction(dik))

    return false;
}

void CGameUI::StartTrade(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner)
{
    if (!window_events::may_trade(pOtherOwner ? pOtherOwner->cast_game_object() : nullptr))
        return;

    ActorMenu->SetActor(number_of(pActorInv));
    ActorMenu->SetPartner(number_of(pOtherOwner));

    // The mode starts the backpack scene (InventorySource.cpp): every route into a trade passes through it, this one and
    // CScriptGameObject::StartTrade, which is the route the game's own dialogs take.
    ActorMenu->SetMenuMode(mmTrade);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartUpgrade(CInventoryOwner* pActorInv, CInventoryOwner* pMech)
{
    ActorMenu->SetActor(number_of(pActorInv));
    ActorMenu->SetPartner(number_of(pMech));

    ActorMenu->SetMenuMode(mmUpgrade);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartTalk(bool disable_break)
{
    ui::hud().tasks_shown = false;
    ui::talk().unbreakable = disable_break;
    TalkMenu->ShowDialog(true);
}

void CGameUI::StartCarBody(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner) // Deadbody search
{
    if (TopInputReceiver() || !window_events::may_search(pOtherOwner ? pOtherOwner->cast_game_object() : nullptr))
        return;

    ActorMenu->SetActor(number_of(pActorInv));
    ActorMenu->SetPartner(number_of(pOtherOwner));

    ActorMenu->SetMenuMode(mmDeadBodySearch);
    ActorMenu->ShowDialog(true);
}

void CGameUI::StartCarBody(CInventoryOwner* pActorInv, CInventoryBox* pBox) // Deadbody search
{
    VERIFY(pBox);
    if (TopInputReceiver() || !window_events::may_search(pBox))
        return;

    ActorMenu->SetActor(number_of(pActorInv));
    ActorMenu->SetInvBox(pBox->ID());

    ActorMenu->SetMenuMode(mmDeadBodySearch);
    ActorMenu->ShowDialog(true);
}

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

void let_go_of_hands(bool stop_moves)
{
    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : nullptr;
    if (!actor)
        return;
    if (stop_moves)
        actor->StopAnyMove();
    actor->IR_OnKeyboardRelease(kWPN_ZOOM);
    actor->IR_OnKeyboardRelease(kWPN_FIRE);
}

void CGameUI::OnTakesOver(bool stop_moves) { let_go_of_hands(stop_moves); }

void CGameUI::StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    // Whatever opens the PDA opens it on the device in the player's hands, where he sees them. A window that is on the
    // device already is no dialog to start: it is lowered or closed.
    if (pDialog == PdaMenu && da_pda3d::toggle())
        return;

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
    Level().ChangeLevel(m_game_vertex_id, m_level_vertex_id, m_position, m_angles);
}

void CChangeLevelWnd::OnCancel()
{
    HideDialog();
    if (m_b_position_cancel)
        Actor()->MoveActor(m_position_cancel, m_angles_cancel);
}

bool CChangeLevelWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    if (keyboard_action != WINDOW_KEY_PRESSED)
        return false;
    // The same window is shown for a forbidden transition with other text and no Yes button, hence the gate.
    if (IsBinded(kQUIT, dik))
        OnCancel();
    else if (m_b_allow_change_level && (dik == SDL_SCANCODE_SPACE || dik == SDL_SCANCODE_RETURN || dik == SDL_SCANCODE_KP_ENTER))
        OnOk();
    else // The gamepad steps through the answers and presses the one under the focus.
        return !CPadStage::IsButton(dik);
    return true;
}

CUIWindow* CChangeLevelWnd::PadEntry() { return m_messageBox->FirstAnswer(); }

bool g_block_pause = false;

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
        Device.Pause(true, true, true, "change of level");
    }
    else
    {
        g_block_pause = false;
        Device.Pause(false, true, true, "change of level");
    }
}

#pragma once

#include "Common/object_interfaces.h"
#include "base/inventory_space.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrCore/Events/Notifier.h"
#include "xrEngine/CustomHUD.h"
#include "object/script_game_object.h"
#include "xrCommon/xr_string.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "xrUICore/UIMessages.h"

struct CUIDebugState;

// fwd. decl.
class game_cl_GameState;
class CUICaption;
class CUIStatic;
class CUIWindow;
class CUIXml;
class CUIActorMenu;
class CUIPdaWnd;
class CUIMainIngameWnd;
class CUIMessagesWindow;
class CUIDangers;
class CUIDebugMenuWnd;
class CUIHudAim;
class CUIWeaponWheel;
class CUILessonCard;
class CUITalkWnd;
class CUIMessageBox;
class CChangeLevelWnd;
class CInventoryBox;
class CInventoryOwner;

class StaticDrawableWrapper : public IPureDestroyableObject
{
public:
    CUIStatic* m_static;
    float m_endTime;
    shared_str m_name;
    UISurface m_surface;
    bool m_among_effects{}; // the HUD shows it in its own row

    StaticDrawableWrapper();
    virtual void destroy();
    void Draw();
    void Update();
    CUIStatic* wnd() { return m_static; }
    bool IsActual() const;
};

class CGameUI final : public FactoryObjectBase, public CDialogHolder, public CUIResetNotifier
{
protected:
    CUIWindow* Window;
    CUIXml* MsgConfig;
    xr_vector<StaticDrawableWrapper*> CustomStatics;
    CUIActorMenu* ActorMenu;
    CUIPdaWnd* PdaMenu;
    bool showGameIndicators; // the wish of the game and its scripts; of the crosshair it is HUD_CROSSHAIR_RT
    xr_vector<u16> m_lent_eyes; // of the creatures the player sees by the eyes of
    CEventNotifierCallback::CID m_script_reset_cid;
    // What each of the windows of the game's own drew.
    UISurface m_window_surface, m_hud_surface, m_aim_surface, m_messages_surface, m_wheel_surface, m_lesson_surface,
        m_dangers_surface;
    CUIHudAim* Aim{};
    CUIDangers* Dangers{};

public:
    CUIMainIngameWnd* UIMainIngameWnd;
    CUIMessagesWindow* m_pMessagesWnd;
    CUITalkWnd* TalkMenu;
    CChangeLevelWnd* UIChangeLevelWnd;
    // made on the first opening (ToggleDebugMenu)
    CUIDebugMenuWnd* DebugMenu{};
    CUIWeaponWheel* Wheel{};
    CUILessonCard* LessonCard{};

    CGameUI();
    ~CGameUI() override;
    void Render();
    bool IR_UIOnKeyboardPress(int dik) override;
    void OnFrame() override;
    void OnUIReset() override;
    CUIActorMenu& GetActorMenu() const { return *ActorMenu; }
    CUIWeaponWheel* WeaponWheel() const { return Wheel; }
    CUIPdaWnd& GetPdaMenu() const { return *PdaMenu; }
    // Null-safe access for the 3D PDA paths: OnUIReset destroys and rebuilds the dialog
    // mid-session (resolution/language/style change), so callers must re-query every time.
    CUIPdaWnd* GetPdaMenuPtr() const { return PdaMenu; }
    bool ShowActorMenu();
    void HideActorMenu();
    void UpdateActorMenu();
    CScriptGameObject* CurrentItemAtCell();
    bool ShowPdaMenu();
    void HidePdaMenu();
    void ShowMessagesWindow();
    void HideMessagesWindow();
    void ShowGameIndicators(bool show) { showGameIndicators = show; }
    bool GameIndicatorsShown() const { return showGameIndicators && !HidesIndicators(); }
    void OnTakesOver(bool stop_moves) override;
    void ShowCrosshair(bool show) { psHUD_Flags.set(HUD_CROSSHAIR_RT, show); }
    bool CrosshairShown() const { return psHUD_Flags.test(HUD_CROSSHAIR_RT) && !HidesIndicators() && m_lent_eyes.empty(); }
    // Nobody aims by the eyes of a creature.
    void LendEyes(u16 creature, bool lent);
    void HideShownDialogs();
    void ReinitDialogs();
    // The debug menu over the game or away.
    void ToggleDebugMenu();
    void StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators) override;
    void StopDialog(CUIDialogWnd* pDialog) override;
    void StartTalk(bool disable_break);
    void StartTrade(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner);
    void StartUpgrade(CInventoryOwner* pActorInv, CInventoryOwner* pMech);
    void StartCarBody(CInventoryOwner* pActorInv, CInventoryOwner* pOtherOwner);
    void StartCarBody(CInventoryOwner* pActorInv, CInventoryBox* pBox);
    void ChangeLevel(GameGraph::_GRAPH_ID game_vert_id, u32 level_vert_id, Fvector pos, Fvector ang, Fvector pos2,
        Fvector ang2, bool b, const shared_str& message, bool b_allow_change_level);
    // The round signs of the scripts go to the row of the effects.
    void GatherScriptSigns();
    StaticDrawableWrapper* AddCustomStatic(const char* id, bool singleInstance, float ttlDefault = -1.0f);
    StaticDrawableWrapper* GetCustomStatic(const char* id);
    void RemoveCustomStatic(const char* id);
    // The node answer_<name> for its time, in place of the answer before it; false: the layout has none.
    bool ShowAnswer(pcstr name);
    void UnLoad();
    void Load();
    void OnConnected();
    void update_fake_indicators(u8 type, float power);
    void enable_fake_indicators(bool enable);

    pcstr GetDebugType() override { return "CGameUI"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;
    void FillDebugInfo() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CDialogHolder);
};

class CChangeLevelWnd final : public CUIDialogWnd
{
    CUIMessageBox* m_messageBox;
    using inherited = CUIDialogWnd;
    void OnCancel();
    void OnOk();

public:
    GameGraph::_GRAPH_ID m_game_vertex_id;
    u32 m_level_vertex_id;
    Fvector m_position;
    Fvector m_angles;
    Fvector m_position_cancel;
    Fvector m_angles_cancel;
    bool m_b_position_cancel;
    bool m_b_allow_change_level;
    shared_str m_message_str;

    CChangeLevelWnd();
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    bool WorkInPause() const override { return true; }
    void Show(bool status) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    // Its buttons carry the answers.
    pcstr BackWords() const override { return nullptr; }
    CUIWindow* PadEntry() override;

    pcstr GetDebugType() override { return "CChangeLevelWnd"; }
};

CGameUI* CurrentGameUI();

// A window took the input: the hands of the player let go of the trigger and of the sight, and he stands still.
void let_go_of_hands(bool stop_moves);

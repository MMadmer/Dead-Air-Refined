#include "pch.hpp"
#include "xrInterface/Views/Lessons/UIGameTutorial.h"
#include "xrInterface/Model/Tutorials.h"
#include "xrInterface/Stage/UIHintStrip.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "Common/object_broker.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrEngine/IGame_Persistent.h"
#include "xrScriptEngine/Functor.hpp"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\tutorials.ltx
struct TutorialLook
{
    float way_back_for, way_back_height, way_back_margin;
    u32 gray, gray_wide;

    void Read(const Tuning::Section& in)
    {
        in(way_back_for, "way_back_for");
        in(way_back_height, "way_back_height");
        in(way_back_margin, "way_back_margin");
        in(gray, "gray", 0, 255);
        in(gray_wide, "gray_wide", 0, 255);
    }
};
const Tuning::Table<TutorialLook> g_tutorial_look{"engine_tutorials"};
} // namespace

void CallFunction(shared_str const& func)
{
    luabind::functor<void> functor_to_call;
    [[maybe_unused]] const bool functor_exists = GEnv.ScriptEngine->functor(func.c_str(), functor_to_call);
    THROW3(functor_exists, "Cannot find script function described in tutorial item ", func.c_str());
    if (functor_to_call.is_valid())
        functor_to_call();
}

void CallFunctions(xr_vector<shared_str>& functions)
{
    for (const auto& f : functions)
        CallFunction(f);
}

void CUISequenceItem::Load(CUIXml* xml, int idx)
{
    XML_NODE _stored_root = xml->GetLocalRoot();
    xml->SetLocalRoot(xml->NavigateToNode("item", idx));
    int disabled_cnt = xml->GetNodesNum(xml->GetLocalRoot(), "disabled_key");

    for (int i = 0; i < disabled_cnt; ++i)
    {
        LPCSTR str = xml->Read("disabled_key", i, nullptr);
        m_disabled_actions.push_back(ActionNameToId(str));
    }

    int j;
    int f_num = xml->GetNodesNum(xml->GetLocalRoot(), "function_on_start");
    m_start_lua_functions.resize(f_num);
    for (j = 0; j < f_num; ++j)
        m_start_lua_functions[j] = xml->Read(xml->GetLocalRoot(), "function_on_start", j, nullptr);

    f_num = xml->GetNodesNum(xml->GetLocalRoot(), "function_on_stop");
    m_stop_lua_functions.resize(f_num);
    for (j = 0; j < f_num; ++j)
        m_stop_lua_functions[j] = xml->Read(xml->GetLocalRoot(), "function_on_stop", j, nullptr);

    m_check_lua_function = xml->Read(xml->GetLocalRoot(), "function_check_start", 0, nullptr);
    m_onframe_lua_function = xml->Read(xml->GetLocalRoot(), "function_on_frame", 0, nullptr);

    xml->SetLocalRoot(_stored_root);
}

bool CUISequenceItem::AllowKey(int dik)
{
    xr_vector<int>::iterator it =
        std::find(m_disabled_actions.begin(), m_disabled_actions.end(), GetBindedAction(dik));
    if (it == m_disabled_actions.end())
        return true;
    else
        return false;
}

void CUISequenceItem::Update()
{
    if (m_onframe_functor.is_valid())
        m_onframe_functor(current_factor());
}

void CUISequenceItem::Start()
{
    CallFunctions(m_start_lua_functions);
    if (m_onframe_lua_function.size())
    {
        [[maybe_unused]] bool functor_exists =
            GEnv.ScriptEngine->functor(m_onframe_lua_function.c_str(), m_onframe_functor);
        THROW3(
            functor_exists, "Cannot find script function described in tutorial item ", m_onframe_lua_function.c_str());
    }
}

bool CUISequenceItem::Stop(bool bForce)
{
    CallFunctions(m_stop_lua_functions);
    return true;
}

CUISequencer::CUISequencer()
{
    m_UIWindow = nullptr;
    m_pStoredInputReceiver = nullptr;
    m_name = nullptr;
    m_flags.zero();
}

CUISequencer::~CUISequencer() = default;

CUISequenceItem::~CUISequenceItem() { leave_the_clock(); }

void CUISequenceItem::leave_the_clock() const { Device.Pause(false, true, true, "tutorial item", this); }

bool CUISequencer::Plays(const CUISequenceItem* item)
{
    return IsActive() && !m_sequencer_items.empty() && m_sequencer_items.front() == item;
}

void CUISequencer::HintWayBack()
{
    const float height = g_tutorial_look->way_back_height, edge = g_tutorial_look->way_back_margin;
    if (!m_hint)
        m_hint = std::make_unique<CUIHintStrip>();
    SHint hint;
    hint.key = UIPadGlyph::InUse() ? GetActionDik(kUI_BACK, 2) : GetActionDik(kQUIT, 0);
    hint.words = StringTable().translate("st_tutorial_skip");
    m_hint->Show({std::move(hint)});
    const float right = UI_BASE_WIDTH - edge * UI().get_current_kx(), bottom = UI_BASE_HEIGHT - edge;
    m_hint->SetWndRect(Frect().set(right - m_hint->Length(), bottom - height, right, bottom));
    m_hint_until = Device.ContinualSeconds() + g_tutorial_look->way_back_for;
}

bool CUISequencer::Start(LPCSTR tutor_name)
{
    VERIFY(m_sequencer_items.empty());

    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "game_tutorials.xml");

    const int items_count = uiXml.GetNodesNum(tutor_name, 0, "item");
    if (items_count <= 0)
    {
        Msg("! can't find tutorial [%s]", tutor_name);
        return false;
    }

    uiXml.SetLocalRoot(uiXml.NavigateToNode(tutor_name, 0));

    ui::tutorials().each_frame(this, true);

    m_name = tutor_name;
    m_UIWindow = xr_new<CUIWindow>("Window");

    m_flags.set(etsPlayEachItem, !!uiXml.ReadInt("play_each_item", 0, 0));
    m_flags.set(etsPersistent, !!uiXml.Read("persistent", 0, nullptr));
    m_flags.set(etsOverMainMenu, !!uiXml.Read("over_main_menu", 0, nullptr));
    const int depth = uiXml.ReadInt("render_prio", 0, CRenderDevice::OverlayTutorial);

    if (UI().is_widescreen() && uiXml.NavigateToNode("global_wnd_16", 0))
    {
        const u32 gray = g_tutorial_look->gray_wide;
        CUIXmlInit::AssignColor("tut_gray", color_rgba(gray, gray, gray, 255));
        CUIXmlInit::InitWindow(uiXml, "global_wnd_16", 0, m_UIWindow);
    }
    else
    {
        const u32 gray = g_tutorial_look->gray;
        CUIXmlInit::AssignColor("tut_gray", color_rgba(gray, gray, gray, 255));
        CUIXmlInit::InitWindow(uiXml, "global_wnd", 0, m_UIWindow);
    }

    XML_NODE bk = uiXml.GetLocalRoot();
    uiXml.SetLocalRoot(uiXml.NavigateToNode("global_wnd", 0));
    {
        LPCSTR str = uiXml.Read("pause_state", 0, "ignore");
        m_flags.set(etsNeedPauseOn, 0 == xr_stricmp(str, "on"));
        m_flags.set(etsNeedPauseOff, 0 == xr_stricmp(str, "off"));
    }

    LPCSTR snd_name = uiXml.Read("sound", 0, "");
    if (snd_name && snd_name[0])
    {
        m_global_sound.create(snd_name, st_Effect, sg_Undefined);
        VERIFY(m_global_sound._handle() || !Engine.Sound.IsSoundEnabled());
    }
    m_start_lua_function = uiXml.Read("function_on_start", 0, "");
    m_stop_lua_function = uiXml.Read("function_on_stop", 0, "");

    uiXml.SetLocalRoot(bk);

    for (int i = 0; i < items_count; ++i)
    {
        LPCSTR _tp = uiXml.ReadAttrib("item", i, "type", "");
        bool bVideo = 0 == xr_stricmp(_tp, "video");
        CUISequenceItem* pItem = nullptr;
        if (bVideo)
            pItem = xr_new<CUISequenceVideoItem>(this);
        else
            pItem = xr_new<CUISequenceSimpleItem>(this);
        m_sequencer_items.push_back(pItem);
        pItem->Load(&uiXml, i);
    }

    Device.overlays.Add(this, depth);

    CUISequenceItem* pCurrItem = GetNextItem();
    R_ASSERT3(pCurrItem, "no item(s) to start", tutor_name);
    pCurrItem->Start();
    m_pStoredInputReceiver = pInput->CurrentIR();
    IR_Capture();

    m_flags.set(etsActive, TRUE);

    const bool stands = Device.Paused();
    if (m_flags.test(etsNeedPauseOn) && !stands)
        Device.Pause(true, true, true, "tutorial", this);

    if (m_flags.test(etsNeedPauseOff) && stands)
        Device.Run(true, false, "tutorial", this);

    if (m_global_sound._handle())
        m_global_sound.play(nullptr, sm_2D);

    if (m_start_lua_function.size())
        CallFunction(m_start_lua_function);

    return true;
}

CUISequenceItem* CUISequencer::GetNextItem()
{
    CUISequenceItem* result = nullptr;

    while (m_sequencer_items.size())
    {
        luabind::functor<bool> functor_to_call;
        result = m_sequencer_items.front();
        shared_str const f = result->m_check_lua_function;
        if (f.size() == 0)
            break;

        [[maybe_unused]] bool functor_exists = GEnv.ScriptEngine->functor(f.c_str(), functor_to_call);
        THROW3(functor_exists, "Cannot find script function described in tutorial item ", f.c_str());

        bool call_result = true;
        if (functor_to_call.is_valid())
            call_result = functor_to_call();

        if (!call_result)
        {
            m_sequencer_items.pop_front();
            result = nullptr;
        }
        else
        {
            break;
        }
    }

    return result;
}

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

void CUISequencer::Destroy()
{
    Device.Pause(false, true, true, "tutorial", this);
    m_name = nullptr;

    if (m_stop_lua_function.size())
        CallFunction(m_stop_lua_function);

    m_global_sound.stop();
    ui::tutorials().each_frame(this, false);
    Device.overlays.Remove(this);
    if (!m_sequencer_items.empty())
        delete_data(m_sequencer_items);
    m_surface.Drop();
    m_hint_surface.Drop();
    m_hint.reset();
    if (m_UIWindow)
        delete_data(m_UIWindow);
    IR_Release();
    m_flags.set(etsActive, FALSE);
    m_pStoredInputReceiver = nullptr;

    if (!m_on_destroy_event.empty())
        m_on_destroy_event();

    if (g_tutorial == this)
    {
        g_tutorial = nullptr;
    }
    if (g_tutorial2 == this)
    {
        g_tutorial2 = nullptr;
    }
}

void CUISequencer::Stop()
{
    if (m_sequencer_items.size())
    {
        if (m_flags.test(etsPlayEachItem))
        {
            Next();
            return;
        }
        else
        {
            CUISequenceItem* pCurrItem = m_sequencer_items.front();
            pCurrItem->Stop(true);
        }
    }
    Destroy();
}

void CUISequencer::OnFrame()
{
    if (!Device.b_is_Active)
        return;
    if (!IsActive())
        return;

    if (!m_sequencer_items.size())
    {
        Stop();
        return;
    }
    else
    {
        CUISequenceItem* pCurrItem = m_sequencer_items.front();
        if (!pCurrItem->IsPlaying())
            Next();
    }

    if (!m_sequencer_items.size())
    {
        Stop();
        return;
    }

    VERIFY(m_sequencer_items.front());
    m_sequencer_items.front()->Update();
    m_UIWindow->Update();
}

void CUISequencer::OnRender()
{
    if (m_UIWindow->IsShown())
        m_surface.Show(*m_UIWindow);
    if (m_hint && Device.ContinualSeconds() < m_hint_until)
        m_hint_surface.Show(*m_hint);

    VERIFY(m_sequencer_items.size());
    m_sequencer_items.front()->OnRender();
}

void CUISequencer::Next()
{
    CUISequenceItem* pCurrItem = m_sequencer_items.front();
    bool can_stop = pCurrItem->Stop();
    if (!can_stop)
        return;

    m_sequencer_items.pop_front();
    delete_data(pCurrItem);

    if (m_sequencer_items.size())
    {
        pCurrItem = GetNextItem();
        if (pCurrItem)
            pCurrItem->Start();
    }
}

bool CUISequencer::GrabInput()
{
    if (m_sequencer_items.size())
        return m_sequencer_items.front()->GrabInput();
    else
        return false;
}

void CUISequencer::IR_OnMousePress(int btn)
{
    if (m_sequencer_items.size())
        m_sequencer_items.front()->OnMousePress(btn);

    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnMousePress(btn);
}

void CUISequencer::IR_OnMouseRelease(int btn)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnMouseRelease(btn);
}

void CUISequencer::IR_OnMouseHold(int btn)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnMouseHold(btn);
}

void CUISequencer::IR_OnMouseMove(float x, float y)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnMouseMove(x, y);
}

void CUISequencer::IR_OnKeyboardRelease(int dik)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnKeyboardRelease(dik);
}

void CUISequencer::IR_OnKeyboardHold(int dik)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnKeyboardHold(dik);
}

void CUISequencer::IR_OnMouseWheel(float x, float y)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnMouseWheel(x, y);
}

bool CUISequencer::GoBack(int key, bool allowed)
{
    if (!IsBinded(kQUIT, key) && !IsBinded(kUI_BACK, key, EKeyContext::UI))
        return false;
    // Over the main menu (the credits) the way back ends the sequence: the menu goes on under it. Toggling the
    // menu off would take its screen away and leave the sequence drawn over nothing.
    if (allowed || (m_flags.test(etsOverMainMenu) && g_pGamePersistent->IsMainMenuActive()))
    {
        Stop();
        return true;
    }
    if (!ui::tutorials().in_game())
        return false;
    ui::tutorials().go_back();
    return true;
}

void CUISequencer::IR_OnKeyboardPress(int dik)
{
    CUISequenceItem* const item = m_sequencer_items.empty() ? nullptr : m_sequencer_items.front();
    const bool allowed = !item || item->AllowKey(dik);
    if (item)
        item->OnKeyboardPress(dik);

    if (IsActive() && !GoBack(dik, allowed) && allowed && !GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnKeyboardPress(dik);
}

void CUISequencer::IR_OnControllerPress(int key, const ControllerAxisState& state)
{
    CUISequenceItem* const item = m_sequencer_items.empty() ? nullptr : m_sequencer_items.front();
    const bool allowed = !item || item->AllowKey(key);
    if (item)
        item->OnKeyboardPress(key);

    if (IsActive() && !GoBack(key, allowed) && allowed && !GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerPress(key, state);
}

void CUISequencer::IR_OnControllerRelease(int key, const ControllerAxisState& state)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerRelease(key, state);
}

void CUISequencer::IR_OnControllerHold(int key, const ControllerAxisState& state)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerHold(key, state);
}

void CUISequencer::IR_OnControllerStick(int key, const ControllerAxisState& state, float seconds)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerStick(key, state, seconds);
}

void CUISequencer::IR_OnTextInput(pcstr text)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnTextInput(text);
}

void CUISequencer::IR_OnControllerAttitudeChange(Fvector change)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerAttitudeChange(change);
}

void CUISequencer::IR_OnControllerTouch(Fvector2 move)
{
    if (!GrabInput() && m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerTouch(move);
}

// Whoever grabs the input: the gamepad is gone all the same.
void CUISequencer::IR_OnControllerLost()
{
    if (m_pStoredInputReceiver)
        m_pStoredInputReceiver->IR_OnControllerLost();
}

void CUISequencer::IR_OnActivate()
{
    if (!pInput)
        return;

    for (int i = 0; i < CInput::COUNT_KB_BUTTONS; i++)
    {
        if (IR_GetKeyState(i))
        {
            EGameActions action = GetBindedAction(i);
            switch (action)
            {
            case kFWD:
            case kBACK:
            case kL_STRAFE:
            case kR_STRAFE:
            case kLEFT:
            case kRIGHT:
            case kUP:
            case kDOWN:
            case kCROUCH:
            case kACCEL:
            case kL_LOOKOUT:
            case kR_LOOKOUT:
            case kWPN_FIRE:
                IR_OnKeyboardPress(i);
                break;
            default: break;
            };
        };
    }
}

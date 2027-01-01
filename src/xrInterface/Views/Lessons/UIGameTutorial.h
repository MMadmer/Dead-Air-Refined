#pragma once
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/pure.h"
#include "xrEngine/IInputReceiver.h"
#include "xrScriptEngine/Functor.hpp"
#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_array.h"
#include "xrUICore/Paint/UICanvas.h"

#include <memory>

class CUIHintStrip;
class CUIWindow;
class CUIStatic;
class CUISequenceItem;
class CUIXml;
class IUISequenceVideoItem;

class CUISequencer : public pureFrame, public pureRender, public IInputReceiver
{
protected:
    CUIWindow* m_UIWindow;
    UISurface m_surface;
    std::unique_ptr<CUIHintStrip> m_hint;
    UISurface m_hint_surface;
    float m_hint_until{};
    ref_sound m_global_sound;
    xr_deque<CUISequenceItem*> m_sequencer_items;
    pcstr m_name;

    bool GrabInput();
    // The key of the way back ends the sequence or goes to the game. False: it is another one.
    bool GoBack(int key, bool allowed);
    CUISequenceItem* GetNextItem();
    shared_str m_start_lua_function;
    shared_str m_stop_lua_function;

public:
    IInputReceiver* m_pStoredInputReceiver;

    CUISequencer();
    ~CUISequencer() override;

    bool Start(LPCSTR tutor_name);
    void Stop();
    void Next();

    void Destroy(); // be careful

    void OnFrame() override;
    void OnRender() override;
    CUIWindow* MainWnd() { return m_UIWindow; }
    bool IsActive() { return !!m_flags.test(etsActive); }
    // Whether this item is the one that plays: a function it has called may have ended it.
    bool Plays(const CUISequenceItem* item);
    // Shows for a while what key ends the scene.
    void HintWayBack();
    // IInputReceiver
    void IR_OnMousePress(int btn) override;
    void IR_OnMouseRelease(int btn) override;
    void IR_OnMouseHold(int btn) override;
    void IR_OnMouseMove(float x, float y) override;

    void IR_OnKeyboardPress(int dik) override;
    void IR_OnKeyboardRelease(int dik) override;
    void IR_OnKeyboardHold(int dik) override;
    void IR_OnTextInput(pcstr text) override;

    void IR_OnControllerPress(int key, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int key, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int key, const ControllerAxisState& state) override;
    void IR_OnControllerStick(int key, const ControllerAxisState& state, float seconds) override;
    void IR_OnControllerAttitudeChange(Fvector change) override;
    void IR_OnControllerTouch(Fvector2 move) override;
    void IR_OnControllerLost() override;

    void IR_OnMouseWheel(float x, float y) override;
    void IR_OnActivate() override;
    bool Persistent() { return !!m_flags.test(etsPersistent); }
    pcstr GetTutorName() { return m_name; }
    Delegate<void()> m_on_destroy_event;

    enum
    {
        etsNeedPauseOn = (1 << 0),
        etsNeedPauseOff = (1 << 1),
        etsPersistent = (1 << 3),
        etsPlayEachItem = (1 << 4),
        etsActive = (1 << 5),
        etsOverMainMenu = (1 << 6),
    };
    Flags32 m_flags;
};

class CUISequenceItem
{
    xr_vector<int> m_disabled_actions;

protected:
    enum
    {
        etiNeedPauseOn = (1 << 0),
        etiNeedPauseOff = (1 << 1),
        etiCanBeStopped = (1 << 3),
        etiGrabInput = (1 << 4),
        etiNeedPauseSound = (1 << 5),
        etiStoredCursorState = (1 << 6),
        eti_last = 7,
    };
    xr_vector<shared_str> m_start_lua_functions;
    xr_vector<shared_str> m_stop_lua_functions;
    luabind::functor<void> m_onframe_functor;

    Flags32 m_flags;
    CUISequencer* m_owner;

    // The clock and the sounds are let go of or stopped again, as others want them.
    void leave_the_clock() const;
    virtual float current_factor() { return 1; }
public:
    CUISequenceItem(CUISequencer* owner) : m_owner(owner) { m_flags.zero(); }
    virtual ~CUISequenceItem();
    virtual void Load(CUIXml* xml, int idx) = 0;

    virtual void Start();
    virtual bool Stop(bool bForce = false) = 0;

    virtual void Update();
    virtual void OnRender() = 0;
    virtual void OnKeyboardPress(int dik) = 0;
    virtual void OnMousePress(int btn) = 0;
    virtual void OnControllerPress(int key) = 0;

    virtual bool IsPlaying() = 0;

    bool AllowKey(int dik);
    bool GrabInput() { return !!m_flags.test(etiGrabInput); }
    shared_str m_check_lua_function;
    shared_str m_onframe_lua_function;
};

class CUISequenceSimpleItem : public CUISequenceItem
{
    using inherited = CUISequenceItem;
    struct SSubItem final
    {
        CUIStatic* m_wnd;
        float m_start{};
        float m_length{};
        bool m_visible{};

        SSubItem(CUIStatic* wnd) : m_wnd(wnd)
        {
            R_ASSERT(m_wnd);
        }

        void Start();
        void Stop();
    };
    using SubItemVec = xr_vector<SSubItem>;
    SubItemVec m_subitems;
    struct SActionItem
    {
        EGameActions m_action;
        shared_str m_functor;
        bool m_bfinalize;
    };

public:
    CUIWindow* m_UIWindow;
    ref_sound m_sound;
    float m_time_start;
    float m_time_length;
    string64 m_pda_section;
    Fvector2 m_desired_cursor_pos;
    EGameActions m_continue_action_guard;
    xr_vector<SActionItem> m_actions;

public:
    CUISequenceSimpleItem(CUISequencer* owner) : CUISequenceItem(owner) {}
    ~CUISequenceSimpleItem() override;
    void Load(CUIXml* xml, int idx) override;

    void Start() override;
    bool Stop(bool bForce = false) override;

    void Update() override;
    void OnRender() override;
    void OnKeyboardPress(int dik) override;
    void OnMousePress(int btn) override;
    void OnControllerPress(int key) override;

    bool IsPlaying() override;

protected:
    float current_factor() override;
};

class CUISequenceVideoItem : public CUISequenceItem
{
    using inherited = CUISequenceItem;

    static constexpr size_t channels_count = 2;
    xr_array<ref_sound, channels_count> m_sound;

    FactoryPtr<IUISequenceVideoItem> m_texture;

    enum
    {
        etiPlaying = (1 << (eti_last + 0)),
        etiNeedStart = (1 << (eti_last + 1)),
        etiDelayed = (1 << (eti_last + 2)),
        etiBackVisible = (1 << (eti_last + 3)),
    };

    float m_delay;
    CUIStatic* m_wnd;
    CUIStatic* m_wnd_bg;
    u32 m_time_start;
    u32 m_sync_time;

public:
    CUISequenceVideoItem(CUISequencer* owner);
    ~CUISequenceVideoItem() override;
    void Load(CUIXml* xml, int idx) override;

    void Start() override;
    bool Stop(bool bForce = false) override;

    void Update() override;
    void OnRender() override;
    void OnKeyboardPress(int dik) override;
    void OnMousePress(int btn) override { OnKeyboardPress(btn); }
    void OnControllerPress(int key) override { OnKeyboardPress(key); }

    bool IsPlaying() override;
};

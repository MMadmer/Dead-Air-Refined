#pragma once

#include "IInputReceiver.h"
#include "Include/xrRender/ImGuiRender.h"

#include <imgui.h>

namespace xray::editor
{
class XR_NOVTABLE ide_tool
{
    bool is_opened{};

public:
    ide_tool();
    virtual ~ide_tool();

    // Every frame of the visible states, whether the tool's window is open or not.
    virtual void on_tool_frame() = 0;
    // The windows have been hidden.
    virtual void on_tool_hidden() {}

    virtual pcstr tool_name() const = 0;

    bool& get_open_state() { return is_opened; }
    bool is_open() const { return is_opened; }
    virtual bool is_active() const { return is_opened; }
    // Whether the game's scripts leave the weather and the time alone while the tool is open, and the pause key is its.
    virtual bool holds_world() const { return true; }

    ImGuiWindowFlags get_default_window_flags() const;

    virtual void reset_settings() {}
    virtual void apply_setting(pcstr /*line*/) {}
    virtual void apply_settings() {}
    virtual void save_settings(ImGuiTextBuffer* /*buffer*/) const {}
    virtual size_t estimate_settings_size() const { return 0; }
};

class ide final :
    public pureAppActivate,
    public pureAppDeactivate,
    public IInputReceiver
{
    friend class ide_tool;

public:
    enum class visible_state : u8
    {
        hidden, // all ide windows are hidden
        full,   // input captured, opaque windows
        light,  // input not captured, transparent windows
    };

public:
    ide();
    ~ide() override;

    void InitBackend();

    void ProcessEvent(const SDL_Event& event);

    [[nodiscard]]
    bool is_shown() const;
    [[nodiscard]]
    bool holds_world() const;

    [[nodiscard]]
    auto GetState() const { return m_state; }
    void SetState(visible_state state);
    void SwitchToNextState();
    bool IsActiveState() const { return m_state == visible_state::full; }

    void UpdateTextInput(bool force_disable = false);

public:
    // Interface implementations
    void OnFrame();

    void OnAppActivate() override;
    void OnAppDeactivate() override;

    void IR_OnActivate() override;
    void IR_OnDeactivate() override;

    void IR_OnMousePress(int key) override;
    void IR_OnMouseRelease(int key) override;
    void IR_OnMouseHold(int key) override;
    void IR_OnMouseWheel(float x, float y) override;
    void IR_OnMouseMove(float x, float y) override;

    void IR_OnKeyboardPress(int key) override;
    void IR_OnKeyboardRelease(int key) override;
    void IR_OnKeyboardHold(int key) override;
    void IR_OnTextInput(pcstr text) override;

    void IR_OnControllerPress(int key, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int key, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int key, const ControllerAxisState& state) override;

    void IR_OnControllerAttitudeChange(Fvector change) override;

private:
    ImGuiWindowFlags get_default_window_flags() const;

private:
    void ShowMain();

    void RegisterTool(ide_tool* tool);
    void UnregisterTool(const ide_tool* tool);

    void UpdateMouseCursor();
    void UpdateMouseData();

private:
    visible_state m_state{};
    bool m_tool_added{};

    struct ImGuiBackend
    {
        Uint32 mouse_window_id{};
        int    mouse_last_leave_frame{};
        bool   mouse_can_report_hovered_viewport{};
        bool   text_input_enabled{};
    };
    ImGuiBackend m_imgui_backend{};

    xr_vector<ide_tool*> m_tools;
};
} // namespace xray::editor

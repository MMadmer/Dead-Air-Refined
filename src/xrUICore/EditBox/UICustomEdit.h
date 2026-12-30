#pragma once
#include "xrUICore/Static/UIStatic.h"

namespace text_editor
{
class line_edit_control;
enum init_mode : u32;
};

class CUICustomEdit : public CUIStatic
{
protected:
    u8 ShapeLook() const override;

protected:
    using inherited = CUIStatic;

public:
    CUICustomEdit();
    ~CUICustomEdit() override;

    void Init(u32 max_char_count, bool number_only_mode = false, bool read_mode = false, bool fn_mode = false);

    virtual void InitCustomEdit(Fvector2 pos, Fvector2 size);
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;

    bool OnTextInput(pcstr text) override;

    void Update() override;
    void Draw() override;
    void DrawText() override;
    void Show(bool status) override;

    void CaptureFocus(bool bCapture);
    // the player is typing into it
    bool IsInputFocused() const { return m_bInputFocus; }
    // the one the player is typing into
    static CUICustomEdit* Focused() { return s_focused; }
    void Commit() { press_commit(); }
    void SetNextFocusCapturer(CUICustomEdit* next_capturer) { m_next_focus_capturer = next_capturer; };
    void ClearText();
    void SetText(LPCSTR str) override;
    LPCSTR GetText() const override;
    // What a password holds is nobody's to hear.
    xr_string Spoken() const override { return {}; }
    xr_string SpokenValue() const override;

    void Enable(bool status) override;

    void SetPasswordMode(bool mode = true);
    void SetMultilineMode(bool mode = true);

    pcstr GetDebugType() override { return "CUICustomEdit"; }

protected:
    void Register_callbacks();

    void nothing();
    void press_escape();
    void press_commit();
    void press_tab();
    void insert_newline();

protected:
    static inline CUICustomEdit* s_focused{};
    using Callback = Delegate<void()>;

    static constexpr size_t EDIT_BUF_SIZE = 256;

    text_editor::line_edit_control* m_editor_control;
    text_editor::line_edit_control& ec();
    text_editor::line_edit_control const& ec() const;

    u32 m_last_key_state_time;
    char m_out_str[EDIT_BUF_SIZE];
    float m_dx_cur;

    bool m_bInputFocus;
    bool m_force_update;
    bool m_read_mode;
    bool m_multiline{};
    // Multiline: how far the text is scrolled up, and the cursor/length it last followed.
    float m_scroll{};
    float m_text_top{ -1.f }; // the authored text offset, taken on the first draw
    size_t m_follow_cursor{ size_t(-1) };
    size_t m_follow_length{};

    CUICustomEdit* m_next_focus_capturer;
};

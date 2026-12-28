#pragma once
#include "xrUICore/Options/UIOptionsItem.h"
#include "xrUICore/InteractiveBackground/UI_IB_Static.h"

class CUI3tButton;

class CUITrackBar final : public CUI_IB_FrameLineWnd, public CUIOptionsItem
{
public:
    CUITrackBar();
    ~CUITrackBar() override;

    // CUIOptionsItem
    void ShowOptValue() override; // opt->current
    void SetDefaultOptValue() override; // default->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    void Draw() override;
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    // CUIWindow
    void InitTrackBar(Fvector2 pos, Fvector2 size);
    void Enable(bool status) override;
    xr_string SpokenValue() const override;
    void SetInvert(bool v) { m_b_invert = v; }
    bool GetInvert() const { return m_b_invert; };
    void SetStep(float step);
    void SetType(bool b_float) { m_b_is_float = b_float; };
    void SetBoundReady(bool b_ready) { m_b_bound_already_set = b_ready; };
    bool GetCheck();
    void SetCheck(bool b);
    int GetIValue() { return m_i.val; }
    float GetFValue() { return m_f.val; }
    void SetOptIBounds(int imin, int imax);
    void SetOptFBounds(float fmin, float fmax);

    // Moves the runner there, as the player would.
    void SetValue(float value);
    void StepLeft();
    void StepRight();

    pcstr GetDebugType() override { return "CUITrackBar"; }

    CUIStatic* m_static;
    shared_str m_static_format;

protected:
    void UpdatePos();
    void UpdatePosRelativeToMouse();

    CUI3tButton* m_pSlider;
    float m_lit{}; // the share of the scale up to the runner's middle
    bool m_b_invert;
    bool m_b_is_float;
    bool m_b_mouse_capturer;
    bool m_b_bound_already_set;

    template <typename T>
    struct Values
    {
        T val, max, min, step, opt_backup_value;
    };
    union
    {
        Values<float> m_f;
        Values<int> m_i;
    };
};

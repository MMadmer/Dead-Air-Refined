#pragma once

#include "xrEngine/xr_level_controller.h"
#include "xrUICore/Static/UIStatic.h"

#include <optional>

class CUIButton : public CUIStatic
{
protected:
    using inherited = CUIStatic;

public:
    CUIButton();
    ~CUIButton() override;

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    virtual void OnClick();

    //прорисовка окна
    void DrawTexture() override;
    void DrawText() override;
    void Draw() override;

    void Update() override;
    void Enable(bool status) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    void OnFocusLost() override;

    //состояния в которых находится кнопка
    enum E_BUTTON_STATE : u8
    {
        BUTTON_NORMAL, //кнопка никак не затрагивается
        BUTTON_PUSHED, //в нажатом сотоянии
        BUTTON_UP //при удерживаемой кнопки мыши
    };

    //заново подготовить состояние
    void Reset() override;

    // Установка состояния кнопки: утоплена, не утоплена
    void SetButtonState(E_BUTTON_STATE eBtnState)
    {
        if (Change(m_eButtonState, eBtnState))
            OnButtonState();
    }
    E_BUTTON_STATE GetButtonState() const { return m_eButtonState; }
    // Поведение кнопки как переключателя реализовано пока только в режиме NORMAL_PRESS
    void SetButtonAsSwitch(bool bAsSwitch) { m_bIsSwitch = bAsSwitch; }
    // Работа с акселератором
    // Код акселератора берётся из файла SDL3/SDL_scancode.h.
    // Например: кнопка A - код 4 (SDL_SCANCODE_A)
    void SetAccelerator(int iAccel, bool isKey, size_t idx);
    bool IsAccelerator(int iAccel) const;
    // The sign of the gamepad in place of the accelerators' own: what presses the button now; kNOTBINDED: nothing does.
    void SetPadSign(EGameActions action) { Change(m_pad_sign, std::optional{action}); }

    shared_str m_hint_text;
    xr_string Spoken() const override;

    pcstr GetDebugType() override { return "CUIButton"; }

protected:
    // The button is held or let go, checked or cleared.
    virtual void OnButtonState() {}
    // Gives the parts of the button the look of its state, before they are drawn.
    virtual void Restate() { ApplySkinTextColor(true); }
    u8 ShapeLook() const override;
    // The caption takes the colour the skin gives the current look; a look without one gets back the
    // caption's own colour when `restore` (a 3t button sets its own colours instead).
    void ApplySkinTextColor(bool restore);
    u32 m_skinTextBase{};
    bool m_skinTextBaseSet{};

    struct alignas(2) ButtonAccelerator
    {
        s16  accel : 15;
        bool isKey : 1;
    };

    ButtonAccelerator m_accelerators[4]{};
    std::optional<EGameActions> m_pad_sign;
    E_BUTTON_STATE m_eButtonState;
    bool m_bIsSwitch;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic, CUIWindow);
};

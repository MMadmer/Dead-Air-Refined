#pragma once

#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Options/UIOptionsItem.h"
#include "xrUICore/Static/UIShapeStyle.h"

class UIHint;

class CUICheckButton final : public CUI3tButton, public CUIOptionsItem
{
    using inherited = CUI3tButton;

public:
    CUICheckButton();

    // CUIOptionsItem
    void ShowOptValue() override; // opt->current
    void SetDefaultOptValue() override; // default->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnMouseDown(int mouse_btn) override;

    void InitCheckButton(Fvector2 pos, Fvector2 size, LPCSTR texture_name);

    xr_string SpokenValue() const override;

    //состояние кнопки
    IC bool GetCheck() const { return GetButtonState() == BUTTON_PUSHED; }
    IC void SetCheck(bool ch) { SetButtonState(ch ? BUTTON_PUSHED : BUTTON_NORMAL); }
    void SetDependControl(CUIWindow* pWnd);
    // the tick a skinned check box shows while it is on (the <mark> node of its layout)
    void SetCheckMark(const SUIShapeStyle& mark) 
    {
        m_mark = mark;
        m_has_mark = true;
        Stale();
    }
    void Draw() override;
    void ShapeRect(Frect& rect) const override;

    pcstr GetDebugType() override { return "CUICheckButton"; }

private:
    void OnButtonState() override;

    bool m_opt_backup_value{};
    void InitTexture2(LPCSTR texture_name);
    CUIWindow* m_pDependControl;
    SUIShapeStyle m_mark;
    bool m_has_mark{};
};

#pragma once

#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Options/UIOptionsItem.h"

struct game_action;
struct keyboard_key;
class CUIColorAnimatorWrapper;

class CUIEditKeyBind final : public CUIStatic, public CUIOptionsItem, public pureKeyMapChanged
{
    bool m_primary;
    bool m_isGamepadBinds;
    game_action* m_action;
    keyboard_key* m_keyboard;
    keyboard_key* m_opt_backup_value;

public:
    CUIEditKeyBind(bool primary, bool isGamepadBinds = false);
    ~CUIEditKeyBind() override;

    // options item
    void AssignProps(const shared_str& entry, const shared_str& group) override;

    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    void SetValue();
    void OnMessage(LPCSTR message) override;

    // Key names follow the keyboard layout: another layout renames the keys shown.
    void OnKeyMapChanged() override { SetValue(); }

    // CUIWindow methods
    void InitKeyBind(Fvector2 pos, Fvector2 size);
    void Update() override;
    bool OnMouseDown(int mouse_btn) override;
    void OnFocusLost() override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;

    void SetText(LPCSTR text) override;
    void SetEditMode(bool b);

    pcstr GetDebugType() override { return "CUIEditKeyBind"; }

protected:
    void BindAction2Key();

    bool m_isEditMode;
};

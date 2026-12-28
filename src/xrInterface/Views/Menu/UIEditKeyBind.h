#pragma once

#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Options/UIOptionsItem.h"
#include "xrUICore/UIMessages.h"

struct game_action;
struct keyboard_key;

// A key of an action. Pressed, it waits for the key: Esc or the gamepad's menu button leaves the one it had, Delete takes
// it away. A cell whose key went to another action shows a cross until the action has one again.
class CUIEditKeyBind final : public CUIStatic, public CUIOptionsItem, public pureKeyMapChanged
{
    bool m_primary;
    bool m_isGamepadBinds;
    bool m_isEditMode{};
    bool m_lost{};
    game_action* m_action{};
    keyboard_key* m_keyboard{};
    keyboard_key* m_opt_backup_value{};
    shared_str m_group;

public:
    CUIEditKeyBind(bool primary, bool isGamepadBinds = false);
    ~CUIEditKeyBind() override;

    // options item
    void AssignProps(const shared_str& entry, const shared_str& group) override;

    void SetCurrentOptValue() override; // opt->current
    void SetDefaultOptValue() override; // default->current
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
    void Draw() override;
    bool OnMouseDown(int mouse_btn) override;
    void OnFocusLost() override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    u8 ShapeLook() const override;

    void SetText(LPCSTR text) override;
    void SetEditMode(bool b);
    [[nodiscard]] bool Waits() const { return m_isEditMode; }

    pcstr GetDebugType() override { return "CUIEditKeyBind"; }

private:
    void Hold(keyboard_key* key);
    void Take(keyboard_key* key);
    void SayWhatEndsIt(bool waits);
};

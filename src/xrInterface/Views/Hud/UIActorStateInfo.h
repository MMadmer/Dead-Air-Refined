// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;
class UIHint;
class ui_actor_state_item;

// The state of the body in the window of things: how full and how healthy the player is, whether he bleeds, the dose that
// was measured last and what protects him. The parts are the nodes of its node; those a layout has none for are not there.
class ui_actor_state_wnd final : public CUIWindow
{
public:
    ui_actor_state_wnd();
    ~ui_actor_state_wnd() override;

    void init_from_xml(CUIXml& xml, pcstr path);

    void Update() override;
    void Draw() override;
    void Show(bool status) override;

    pcstr GetDebugType() override { return "ui_actor_state_wnd"; }

private:
    // The hint as it was drawn: it goes with the cursor.
    struct HintSeen
    {
        shared_str words;
        float x{}, y{};

        bool operator==(const HintSeen&) const = default;
    };

    void ShowDose(const ui::BodyDose& dose);
    void ShowShields(const std::array<float, size_t(ui::BodyShield::Count)>& shields);

    ui_actor_state_item* m_satiety{};
    ui_actor_state_item* m_health{};
    ui_actor_state_item* m_bleeding{};
    ui_actor_state_item* m_radiation{};
    ui_actor_state_item* m_armor{};
    ui_actor_state_item* m_main{};
    std::array<ui_actor_state_item*, size_t(ui::BodyShield::Count)> m_shields{};
    UIHint* m_hint_wnd{};
    HintSeen m_hint_seen;
    ui::Binder m_binder;
};

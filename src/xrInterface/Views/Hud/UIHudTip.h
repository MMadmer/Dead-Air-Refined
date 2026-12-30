// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIItemIcon;
class CUIStatic;
class CUIXml;

// What the key of use would do with the thing before the player: the key and the sign of the act, where the interface has
// a place for it (the node "quick_action"), else the words of the tip ("quick_info"); over them the thing that can be taken
// ("pick_up_item"). Beside the act is the key of the quick strike, while it would kill the man before the player.
class CUIHudTip final : public CUIWindow
{
public:
    explicit CUIHudTip(CUIXml& xml);

    void Update() override;

    pcstr GetDebugType() override { return "CUIHudTip"; }

private:
    class Action;

    void ShowTip();
    void PlaceWords();
    void ShowThing();

    CUIStatic* m_words{};
    Action* m_action{};
    CUIItemIcon* m_thing{};
    u16 m_object{ui::ItemView::NoObject};
    float m_key_room{};
    ui::Binder m_binder;
};

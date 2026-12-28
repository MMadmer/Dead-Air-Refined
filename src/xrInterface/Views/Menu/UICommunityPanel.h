// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Windows/UIWindow.h"

// dar_community_links: the panel shown (1) or not
extern int g_dar_community_links;

// The links of the main menu: the page RemoteConfig takes from the mod's repository, laid over the menu - 768 CSS pixels
// high on any screen, as wide as the screen's aspect makes it -, drawn where it draws something. Each of its links is a
// window of its own under the cursor, for the gamepad and the arrows; it opens the address in the browser.
class CUICommunityPanel final : public CUIWindow
{
public:
    CUICommunityPanel();
    ~CUICommunityPanel() override;

    // The page laid out anew when another came or the screen changed, its picture made anew when the cursor changed what it
    // hovers.
    void Update() override;
    void Draw() override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;

    pcstr GetDebugType() override { return "CUICommunityPanel"; }

private:
    class Link;
    struct Impl;

    [[nodiscard]] const Link* Focused() const;
    void PlaceLinks();

    std::unique_ptr<Impl> m;
    xr_vector<Link*> m_links;
};

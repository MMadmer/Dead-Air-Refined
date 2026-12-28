// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Menu.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;

// What the player saw when he made a save. In a row of a list a save without a picture shows the noise of an old screen, a
// damaged one a cross over it. As the background of a window (quiet="1") it draws nothing then, and what lies under it stays;
// neither does it draw the small square pictures of the saves of older versions.
class CUISaveShot final : public CUIWindow
{
public:
    CUISaveShot() : CUIWindow(CUISaveShot::GetDebugType()) {}

    void InitFromXml(CUIXml& xml, pcstr path);

    // The name of a save; empty: nothing is shown.
    void SetSave(pcstr name);
    // The world as it stands under the menu.
    void SetFrame();

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUISaveShot"; }

private:
    void SetPicture(pcstr texture);
    bool DrawPicture(const Frect& rect);

    shared_str m_name;
    ui::SaveLine m_line;
    CUIStaticItem m_picture;
    CUIStaticItem m_noise;
    shared_str m_texture; // empty: there is no picture
    bool m_loaded{};
    bool m_quiet{};
};

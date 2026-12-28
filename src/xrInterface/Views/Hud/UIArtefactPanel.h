// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIXml;

// The artefacts worn on the belt, as many as there are: the node "artefact_panel" of maingame.xml.
class CUIArtefactPanel final : public CUIWindow
{
public:
    CUIArtefactPanel();

    void InitFromXML(CUIXml& xml, pcstr path, int index);
    // Whether the option of the player decides if it is there.
    [[nodiscard]] bool ByOption() const { return m_by_option; }
    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIArtefactPanel"; }

private:
    Fvector2 m_cell{50.f, 50.f};
    float m_scale{0.5f};
    float m_indent{1.f};
    bool m_down{};
    bool m_by_option{};
    ui::Binder m_binder;
};

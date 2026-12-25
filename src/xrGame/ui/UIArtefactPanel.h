#pragma once
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_defs.h"

class CUIXml;
class CArtefact;
class CUIStaticItem;

class CUIArtefactPanel final : public CUIWindow
{
protected:
    bool m_bVert;
    int m_iIndent;
    float m_fScale;
    Fvector2 m_cell_size;
    xr_vector<Frect> m_vRects;
    // One per rect: an artefact may keep its icon in a texture of its own.
    xr_vector<ui_shader> m_vShaders;
    CUIStaticItem m_StaticItem;

public:
    CUIArtefactPanel();

    void InitIcons(const xr_vector<const CArtefact*>& artefacts);
    void InitFromXML(CUIXml& xml, pcstr path, int index);
    void Draw() override;

    pcstr GetDebugType() override { return "CUIArtefactPanel"; }
};

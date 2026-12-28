// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrUICore/Hint/UIHint.h"

class CUIStatic;
class CUIXml;

// A sign of how the war of the factions goes, its words in the hint.
class UIWarState final : public UIHintWindow
{
public:
    void InitXML(CUIXml& xml, pcstr path, CUIWindow* parent);
    void ClearInfo();
    // False: there is no such sign.
    bool UpdateInfo(pcstr icon, pcstr hint);
    pcstr GetDebugType() override { return "UIWarState"; }

private:
    CUIStatic* m_icon{};
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The filter by tags: a list that opens under its button, over the grid.

#pragma once

#include "xrInterface/Model/Mods.h"

class CUICheckButton;
class CUIXml;

class CUIModsTags final : public CUIWindow
{
public:
    explicit CUIModsTags(ui::Mods& model) : CUIWindow("CUIModsTags"), m_model(model) {}

    // main:tag_list with its row
    bool Init(CUIXml& xml);
    void Show(bool shown) override;
    void Fill();
    [[nodiscard]] bool Any() const; // one of them is on

    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    pcstr GetDebugType() override { return "CUIModsTags"; }

private:
    ui::Mods& m_model;
    CUIXml* m_xml{};
    CUIScrollView* m_list{};
    xr_vector<CUICheckButton*> m_rows; // by the order of the tags
};

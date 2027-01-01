// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIModsTags.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

namespace
{
struct ModsTagsData
{
    shared_str chosen, found, none;
    void Read(const Tuning::Section& in)
    {
        in(chosen, "chosen");
        in(found, "found");
        in(none, "none");
    }
};
const Tuning::Table<ModsTagsData> g_mods_tags{"engine_mods_tags"};
} // namespace

bool CUIModsTags::Init(CUIXml& xml)
{
    if (!xml.NavigateToNode("main:tag_list:row", 0))
        return false;
    m_xml = &xml;
    CUIXmlInit::InitWindow(xml, "main:tag_list", 0, this);
    m_list = UIHelper::CreateScrollView(xml, "main:tag_list:list", this, false);
    Show(false);
    return m_list;
}

void CUIModsTags::Show(bool shown)
{
    CUIWindow::Show(shown);
    // nothing under an open list can be reached by a step
    if (shown)
        UI().Focus().LockToWindow(this);
    else if (UI().Focus().GetLocker() == this)
        UI().Focus().Unlock();
}

void CUIModsTags::Fill()
{
    const auto& tags = m_model.tags.Rows();
    if (m_rows.size() != tags.size())
    {
        m_list->Clear();
        m_rows.clear();
        for (size_t i = 0; i < tags.size(); ++i)
        {
            auto* row = xr_new<CUICheckButton>();
            CUIXmlInit::InitCheck(*m_xml, "main:tag_list:row", 0, row);
            row->SetWidth(m_list->GetDesiredChildWidth());
            row->SetMessageTarget(this);
            m_list->AddWindow(row, true);
            m_rows.push_back(row);
        }
    }
    for (size_t i = 0; i < tags.size(); ++i)
    {
        const ui::ModTag& tag = tags[i].value;
        m_rows[i]->SetText(tag.name.c_str());
        const shared_str& color = tag.on ? g_mods_tags->chosen : tag.any ? g_mods_tags->found : g_mods_tags->none;
        m_rows[i]->SetTextColor(ServiceParts::Color(color.c_str()));
        m_rows[i]->SetCheck(tag.on);
    }
}

bool CUIModsTags::Any() const
{
    return std::ranges::any_of(m_model.tags.Rows(), [](const auto& row) { return row.value.on; });
}

void CUIModsTags::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (message == BUTTON_CLICKED)
        for (size_t i = 0; i < m_rows.size(); ++i)
            if (m_rows[i] == window)
            {
                // a copy: the filter may put the tags in another order
                const xr_string id = m_model.tags[i].id;
                m_model.tag(id);
                return;
            }
    CUIWindow::SendMessage(window, message, data);
}

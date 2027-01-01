// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIActorInfo.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIAnimatedStatic.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
// configs\engine\pda_look.ltx
struct DeedRow
{
    float margin;

    void Read(const Tuning::Section& in) { in(margin, "margin"); }
};
const Tuning::Table<DeedRow> g_deed_row{"engine_pda_deeds"};
} // namespace

// ---- a section
void CUIActorStaticticHeader::Init(CUIXml& xml)
{
    m_name = UIHelper::CreateStatic(xml, "text_1", this);
    m_points = UIHelper::CreateStatic(xml, "text_2", this);
    CUIXmlInit::InitAutoStaticGroup(xml, "auto", 0, this);
    m_id = xml.ReadAttrib(xml.GetLocalRoot(), "id", "foo");
}

void CUIActorStaticticHeader::Show()
{
    // The caption of the list has nothing to count.
    if (m_id == "foo")
        return;
    if (m_id == "reputation")
    {
        const ui::PersonView& player = ui::deeds().player.Get();
        m_points->SetText(player.reputation_words.c_str());
        m_points->SetTextColor(player.reputation_color);
        return;
    }
    const std::optional<int> points = ui::deeds().points(m_id);
    if (points)
        pda::write(m_points, *points);
    else
        m_points->SetText("");
}

// ---- a line
void CUIActorStaticticDetail::Init(CUIXml& xml)
{
    m_number = UIHelper::CreateStatic(xml, "text_0", this);
    m_name = UIHelper::CreateStatic(xml, "text_1", this);
    m_count = UIHelper::CreateStatic(xml, "text_2", this);
    m_points = UIHelper::CreateStatic(xml, "text_3", this);
    CUIXmlInit::InitAutoStaticGroup(xml, "auto", 0, this);
    m_color = m_count->GetTextColor();
    m_height = GetHeight();
}

void CUIActorStaticticDetail::Show(const int number, const ui::DeedView& deed)
{
    string32 words;
    xr_sprintf(words, "%d.", number);
    m_number->SetText(deed.color ? "" : words);
    m_name->SetText(deed.name.c_str());
    m_name->AdjustHeightToText();
    m_count->SetText(deed.count.c_str());
    m_count->SetTextColor(deed.color.value_or(m_color));
    m_points->SetText(deed.points.c_str());
    SetHeight(std::max(m_height, m_name->GetWndPos().y + m_name->GetHeight() + g_deed_row->margin));
}

// ---- the page
bool CUIActorInfoWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_statistic.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);

    CUIFrameWindow* const person = UIHelper::CreateFrameWindow(m_xml, "chicon_frame_window", this);
    m_caption = UIHelper::CreateFrameLine(m_xml, "chicon_frame_line", person);
    auto* const animated = xr_new<CUIAnimatedStatic>();
    animated->SetAutoDelete(true);
    CUIXmlInit::InitAnimatedStatic(m_xml, "a_static", 0, animated);
    m_caption->AttachChild(animated);

    CUIFrameWindow* const info = UIHelper::CreateFrameWindow(m_xml, "info_frame_window", this);
    std::ignore = UIHelper::CreateFrameLine(m_xml, "info_frame_line", info);
    m_details = xr_new<CUIRows>();
    m_details->SetAutoDelete(true);
    info->AttachChild(m_details);
    m_details->InitRows(m_xml, "detail_list");
    m_sections = UIHelper::CreateScrollView(m_xml, "master_list", person);

    CUIWindow* const place = UIHelper::CreateNormalWindow(m_xml, "character_info", person);
    m_character = xr_new<CUICharacterInfo>();
    m_character->SetAutoDelete(true);
    place->AttachChild(m_character);
    m_character->InitCharacterInfo(place->GetWndPos(), place->GetWndSize(), "pda_dialog_character.xml");

    CUIXmlInit::InitAutoStaticGroup(m_xml, "right_auto_static", 0, person);
    CUIXmlInit::InitAutoStaticGroup(m_xml, "left_auto_static", 0, info);

    // From here on the paths begin at the parts.
    const XML_NODE parts = m_xml.NavigateToNode("actor_stats_wnd");
    m_xml.SetLocalRoot(parts);
    const int count = m_xml.GetNodesNum(parts, "master_part");
    for (int i = 0; i < count; ++i)
    {
        auto* const section = xr_new<CUIActorStaticticHeader>();
        CUIXmlInit::InitWindow(m_xml, "master_part", i, section);
        m_xml.SetLocalRoot(m_xml.NavigateToNode("master_part", i));
        section->Init(m_xml);
        m_xml.SetLocalRoot(parts);
        section->act = [this, section] { Open(*section); };
        m_sections->AddWindow(section, true);
    }
    m_details->SetRows(
        [this]() -> CUIWindow* {
            auto* const line = xr_new<CUIActorStaticticDetail>();
            CUIXmlInit::InitWindow(m_xml, m_detail.c_str(), 0, line);
            const XML_NODE root = m_xml.GetLocalRoot();
            m_xml.SetLocalRoot(m_xml.NavigateToNode(m_detail.c_str()));
            line->Init(m_xml);
            m_xml.SetLocalRoot(root);
            return line;
        },
        [this](CUIWindow& line, const int number) {
            static_cast<CUIActorStaticticDetail&>(line).Show(number, m_deeds[number]);
        });

    m_binder.Watch(ui::deeds().player, [this] {
        const u16 player = ui::deeds().player.Get().id;
        if (player != ui::PersonView::Nobody)
            m_character->InitCharacter(player);
        for (CUIWindow* const section : m_sections->Items())
            static_cast<CUIActorStaticticHeader*>(section)->Show();
    });
    return true;
}

void CUIActorInfoWnd::Show(const bool status)
{
    inherited::Show(status);
    if (!status)
        return;
    ui::deeds().Refresh();
    m_binder.Forget();
    m_binder.Show(ui::deeds());
    for (CUIWindow* const window : m_sections->Items())
        if (auto* const section = static_cast<CUIActorStaticticHeader*>(window); section->Opens())
        {
            Open(*section);
            break;
        }
}

void CUIActorInfoWnd::Update()
{
    m_binder.Show(ui::deeds());
    inherited::Update();
}

void CUIActorInfoWnd::Open(CUIActorStaticticHeader& section)
{
    if (!section.Opens())
        return;
    for (CUIWindow* const other : m_sections->Items())
        static_cast<CUIActorStaticticHeader*>(other)->chosen = other == &section;

    const shared_str& id = section.Section();
    const bool relations = id == "reputation";
    string256 name;
    strconcat(name, "st_detail_list_for_", relations ? "community_relations" : id.c_str());
    if (CUIStatic* const title = m_caption->GetTitleText())
        title->SetTextST(name);

    if (relations)
    {
        m_deeds.clear();
        const int count = m_xml.GetNodesNum("relation_communities_list", 0, "r");
        const XML_NODE list = m_xml.NavigateToNode("relation_communities_list");
        for (int i = 0; i < count; ++i)
            m_deeds.push_back(ui::deeds().of_faction(m_xml.Read(list, "r", i, "unknown_community")));
    }
    else
        m_deeds = ui::deeds().of_section(id);

    // The lines of another section may look in another way.
    strconcat(name, "detail_part_", id.c_str());
    const shared_str detail = m_xml.NavigateToNode(name) ? name : "detail_part_def";
    if (std::exchange(m_detail, detail) != detail)
        m_details->Clear();
    m_details->Fill(int(m_deeds.size()));
}

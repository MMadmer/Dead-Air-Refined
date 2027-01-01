#include "pch.hpp"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"

#include "xrCore/Tuning.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\person_card.ltx
struct PersonCard
{
    u32 asked_every, dead_picture;

    void Read(const Tuning::Section& in)
    {
        in(asked_every, "asked_every");
        in(dead_picture, "dead_picture", 0, 255);
    }
};
const Tuning::Table<PersonCard> g_person_card{"engine_person_card"};
} // namespace

void CUICharacterInfo::InitCharacterInfo(Fvector2 pos, Fvector2 size, CUIXml* xml_doc)
{
    SetWndPos(pos);
    SetWndSize(size);
    CUIXml& xml = *xml_doc;

    Create(xml, "icon", eIcon);
    if (!m_icons[eIcon])
    {
        Create(xml, "icon_static", eIcon); // SOC
        if (m_icons[eIcon])
            m_icons[eIcon]->SetStretchTexture(true);
    }
    if (m_icons[eIcon])
        m_original_color = m_icons[eIcon]->GetTextureColor();
    const u32 dim = g_person_card->dead_picture;
    m_deadbody_color = CUIXmlInit::GetColor(xml, "icon:deadbody", 0, color_argb(dim, dim, dim, dim));

    constexpr std::pair<pcstr, UIItemType> parts[] = {
        {"icon_over", eIconOver},
        {"rank_icon", eRankIcon},
        {"rank_icon_over", eRankIconOver},
        {"commumity_icon", eCommunityIcon},
        {"commumity_icon_over", eCommunityIconOver},
        {"commumity_big_icon", eCommunityBigIcon},
        {"commumity_big_icon_over", eCommunityBigIconOver},
        {"name_caption", eNameCaption},
        {"name_static", eName},
        {"role_static", eRole},
        {"rank_caption", eRankCaption},
        {"rank_static", eRank},
        {"community_caption", eCommunityCaption},
        {"community_static", eCommunity},
        {"reputation_caption", eReputationCaption},
        {"reputation_static", eReputation},
        {"relation_caption", eRelationCaption},
        {"relation_static", eRelation},
    };
    for (const auto& [node, type] : parts)
        Create(xml, node, type);

    pUIBio = UIHelper::CreateScrollView(xml, "biography_list", this, false);
}

void CUICharacterInfo::Create(CUIXml& xml, pcstr node, UIItemType type)
{
    m_icons[type] = UIHelper::CreateStatic(xml, node, this, false);
}

void CUICharacterInfo::InitCharacterInfo(Fvector2 pos, Fvector2 size, cpcstr xml_name, cpcstr xml_name2 /*= nullptr*/)
{
    CUIXml uiXml;
    bool result = uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name, false);
    if (!result && xml_name2)
        result = uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name2, false);
    R_ASSERT3(result, "Cannot load XML file", xml_name);
    InitCharacterInfo(pos, size, &uiXml);
}

void CUICharacterInfo::InitCharacterInfo(CUIXml* xml_doc, LPCSTR node_str)
{
    const XML_NODE stored_root = xml_doc->GetLocalRoot();
    const XML_NODE node = xml_doc->NavigateToNode(node_str, 0);
    xml_doc->SetLocalRoot(node);
    const Fvector2 pos{xml_doc->ReadAttribFlt(node, "x"), xml_doc->ReadAttribFlt(node, "y")};
    const Fvector2 size{xml_doc->ReadAttribFlt(node, "width"), xml_doc->ReadAttribFlt(node, "height")};
    InitCharacterInfo(pos, size, xml_doc);
    xml_doc->SetLocalRoot(stored_root);
}

void CUICharacterInfo::InitCharacter(u16 id)
{
    const std::optional<ui::PersonView> person = ui::person()(id);
    if (!person)
    {
        ClearInfo();
        return;
    }
    m_asked_at = Device.dwTimeContinual;
    ShowPerson(*person, !m_shown);
    m_shown = true;
    StayAwake(true);
}

void CUICharacterInfo::ShowPerson(const ui::PersonView& person, bool anew)
{
    if (!anew && person == m_person)
        return;
    const ui::PersonView was = std::exchange(m_person, person);

    if (anew)
        for (CUIStatic* part : m_icons)
            if (part)
                part->Show(true);

    Write(eName, person.name);
    Write(eRole, person.role);
    Write(eRank, person.rank_words);
    Write(eCommunity, person.faction_words);
    Write(eReputation, person.reputation_words);

    // Of the player himself there is no attitude to the player.
    const bool judged = person.attitude != ui::Attitude::None;
    ShowPart(eRelation, judged);
    ShowPart(eRelationCaption, judged);
    if (CUIStatic* relation = m_icons[eRelation]; relation && judged)
    {
        Write(eRelation, person.attitude_words);
        const bool good = person.attitude == ui::Attitude::Friend;
        const bool neutral = person.attitude == ui::Attitude::Neutral;
        u32 color = relation->GetTextColor();
        UITheme::Color(good ? "good" : neutral ? "text_dim" : "negative", color);
        relation->SetTextColor(color);
    }

    if (CUIStatic* icon = m_icons[eIcon])
    {
        if (person.portrait.size() && (anew || person.portrait != was.portrait))
            icon->InitTexture(person.portrait.c_str());
        icon->Show(person.portrait.size() != 0);
        icon->SetTextureColor(person.dead ? m_deadbody_color : m_original_color);
    }

    // A faction that hides its sign has none; a rank without a picture has none either.
    const auto sign = [&](UIItemType type, UIItemType over, const shared_str& now, const shared_str& before)
    {
        ShowPart(type, now.size());
        ShowPart(over, now.size());
        if (CUIStatic* part = m_icons[type]; part && now.size() && (anew || now != before))
            part->InitTexture(now.c_str());
    };
    sign(eRankIcon, eRankIconOver, person.rank_sign, was.rank_sign);
    sign(eCommunityIcon, eCommunityIconOver, person.faction_sign, was.faction_sign);
    sign(eCommunityBigIcon, eCommunityBigIconOver, person.faction_sign_wide, was.faction_sign_wide);

    if (!pUIBio || !pUIBio->IsEnabled() || (!anew && person.bio == was.bio))
        return;
    pUIBio->Clear();
    if (!person.bio.size())
        return;
    auto* text = xr_new<CUIStatic>("Biography");
    text->SetWidth(pUIBio->GetDesiredChildWidth());
    text->SetText(person.bio.c_str());
    text->AdjustHeightToText();
    pUIBio->AddWindow(text, true);
}

void CUICharacterInfo::Write(UIItemType type, const shared_str& words)
{
    if (m_icons[type])
        m_icons[type]->SetText(words.size() ? words.c_str() : "");
}

void CUICharacterInfo::ShowPart(UIItemType type, bool shown)
{
    if (m_icons[type])
        m_icons[type]->Show(shown);
}

void CUICharacterInfo::Update()
{
    inherited::Update();

    if (!m_shown || Device.dwTimeContinual - m_asked_at < g_person_card->asked_every)
        return;
    m_asked_at = Device.dwTimeContinual;
    // One who is gone stays shown as he was.
    if (const std::optional<ui::PersonView> person = ui::person()(m_person.id))
        ShowPerson(*person, false);
    else
    {
        m_shown = false;
        m_person.id = ui::PersonView::Nobody;
        StayAwake(false);
    }
}

void CUICharacterInfo::ClearInfo()
{
    m_person = {};
    m_shown = false;
    StayAwake(false);
    for (int type = eIcon; type < eMaxCaption; ++type)
        ShowPart(UIItemType(type), false);
    if (pUIBio)
        pUIBio->Clear();
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIFactionWarWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIWarState.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
struct PdaWarData
{
    float states_centre, words_gap;
    shared_str bonus_colour;
    u32 bonus_empty;
    void Read(const Tuning::Section& in)
    {
        in(states_centre, "states_centre");
        in(words_gap, "words_gap");
        in(bonus_colour, "bonus_colour");
        in(bonus_empty, "bonus_empty", 0, 255);
    }
};
const Tuning::Table<PdaWarData> g_pda_war{"engine_pda_war"};
} // namespace

bool CUIFactionWarWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_fraction_war.xml", false))
        return false;
    CUIXmlInit::InitWindow(xml, "main_wnd", 0, this);

    if (!UIHelper::CreateFrameWindow(xml, "background", this, false))
        std::ignore = UIHelper::CreateFrameLine(xml, "background", this, false);
    if (!UIHelper::CreateFrameWindow(xml, "center_background", this, false))
        std::ignore = UIHelper::CreateStatic(xml, "center_background", this, false);

    std::ignore = UIHelper::CreateStatic(xml, "target_static", this);
    m_target = UIHelper::CreateStatic(xml, "target_caption", this);
    m_target_words = UIHelper::CreateStatic(xml, "target_decs", this);
    std::ignore = UIHelper::CreateFrameLine(xml, "static_line1", this);

    m_war.push_back(UIHelper::CreateStatic(xml, "state_static", this));
    InitSide(xml, m_our, "our");
    InitSide(xml, m_enemy, "enemy");
    for (const pcstr line : {"static_line2", "static_line3", "static_line4", "static_line_left", "static_line_right"})
        m_war.push_back(UIHelper::CreateFrameLine(xml, line, this));

    constexpr pcstr state_node = "static_vs_state";
    m_states_gap = xml.ReadAttribFlt(state_node, 0, "dx");
    m_states_center = xml.ReadAttribFlt(state_node, 0, "xcenter", g_pda_war->states_centre);
    m_states_row = xr_new<CUIWindow>("War states parent");
    m_states_row->SetAutoDelete(true);
    AttachChild(m_states_row);
    m_states_row->SetWndPos({xml.ReadAttribFlt(state_node, 0, "x"), xml.ReadAttribFlt(state_node, 0, "y")});
    m_war.push_back(m_states_row);
    float x = 0.f;
    for (UIWarState*& state : m_states)
    {
        state = xr_new<UIWarState>();
        state->InitXML(xml, state_node, m_states_row);
        state->set_hint_wnd(hint_wnd);
        state->SetWndPos({x, 0.f});
        x += state->GetWidth() + m_states_gap;
    }

    m_binder.Watch(ui::faction_war().our, [this] { ShowWar(); });
    m_binder.Watch(ui::faction_war().enemy, [this] { ShowWar(); });
    return true;
}

void CUIFactionWarWnd::InitSide(CUIXml& xml, Side& side, const pcstr name)
{
    string128 node;
    const auto of = [&](const pcstr kind, const pcstr part) {
        strconcat(node, kind, name, part);
        return node;
    };
    const auto part = [&](const pcstr what) {
        CUIStatic* const made = UIHelper::CreateStatic(xml, of("static_", what), this);
        m_war.push_back(made);
        return made;
    };
    const auto bar = [&](const pcstr what) {
        CUIProgressBar* const made = UIHelper::CreateProgressBar(xml, of("progress_", what), this);
        m_war.push_back(made);
        return made;
    };
    side.icon = part("_icon");
    part("_icon_over");
    side.name = part("_name");
    for (const pcstr caption : {"_frac_info", "_mem_count", "_resource"})
        part(caption);
    side.power = bar("_state");
    side.members = bar("_mem_count");
    side.resource = bar("_resource");

    const float gap = xml.ReadAttribFlt(of("static_", "_bonuce"), 0, "dx");
    float x = 0.f;
    for (CUIStatic*& bonus : side.bonus)
    {
        bonus = part("_bonuce");
        bonus->SetWndPos({bonus->GetWndPos().x + x, bonus->GetWndPos().y});
        x += bonus->GetWidth() + gap;
    }
}

void CUIFactionWarWnd::Show(const bool status)
{
    for (UIWarState* const state : m_states)
        state->ClearInfo();
    m_binder.Forget();
    inherited::Show(status);
}

void CUIFactionWarWnd::Update()
{
    m_binder.Show(ui::faction_war());
    inherited::Update();
}

void CUIFactionWarWnd::ShowWar()
{
    const ui::FactionStanding& our = ui::faction_war().our.Get();
    const ui::FactionStanding& enemy = ui::faction_war().enemy.Get();

    m_target->SetText(our.target.c_str());
    m_target->AdjustHeightToText();
    m_target_words->SetWndPos({m_target_words->GetWndPos().x,
        m_target->GetWndPos().y + m_target->GetHeight() + g_pda_war->words_gap});
    m_target_words->SetText(our.target_words.c_str());

    const bool war = enemy.id.size() && our.members && our.name.size();
    for (CUIWindow* const part : m_war)
        part->Show(war);
    if (!war)
        return;
    ShowSide(m_our, our);
    ShowSide(m_enemy, enemy);
    ShowStates(our);
}

void CUIFactionWarWnd::ShowSide(const Side& side, const ui::FactionStanding& faction)
{
    const ui::FactionWar& war = ui::faction_war();
    side.name->SetText(faction.name.c_str());
    pda::show_picture(side.icon, faction.icon_big);
    side.power->SetRange(0.f, war.power_most);
    side.power->SetProgressPos(faction.power);
    side.members->SetRange(0.f, float(war.members_most.Get()));
    side.members->SetProgressPos(float(faction.members));
    side.resource->SetRange(0.f, war.resource_most);
    side.resource->SetProgressPos(faction.resource);
    for (size_t i = 0; i < BonusMost; ++i)
        side.bonus[i]->SetTextureColor(int(i) < faction.bonus ? pda::color(g_pda_war->bonus_colour.c_str()) :
                                                                color_rgba(255, 255, 255, g_pda_war->bonus_empty));
}

void CUIFactionWarWnd::ShowStates(const ui::FactionStanding& faction)
{
    float width = 0.f;
    for (int i = 0; i < ui::FactionStanding::WarStates; ++i)
    {
        m_states[i]->ClearInfo();
        if (m_states[i]->UpdateInfo(faction.war_state[i].c_str(), faction.war_state_words[i].c_str()))
            width += m_states[i]->GetWidth() + m_states_gap;
    }
    if (width > 0.f)
        m_states_row->SetWndPos({m_states_center - (width - m_states_gap) * 0.5f, m_states_row->GetWndPos().y});
}

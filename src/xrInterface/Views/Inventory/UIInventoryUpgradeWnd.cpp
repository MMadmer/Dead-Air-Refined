// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIInventoryUpgradeWnd.h"

#include "xrInterface/Views/Inventory/UIBenchPicture.h"
#include "xrInterface/Views/Inventory/UIBenchQuestion.h"
#include "xrInterface/Views/Inventory/UIUpgradeCard.h"
#include "xrInterface/Views/Inventory/UIUpgradeTree.h"
#include "xrInterface/Views/Items/ItemCellLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct BenchTechnicianLook
{
    float attitude_gap;
    void Read(const Tuning::Section& in) { in(attitude_gap, "attitude_gap"); }
};
const Tuning::Table<BenchTechnicianLook> g_bench_technician_look{"engine_bench_technician"};
} // namespace

CUIInventoryUpgradeWnd::CUIInventoryUpgradeWnd(ui::Workshop& model)
    : CUIWindow("CUIInventoryUpgradeWnd"), m_model(model)
{
    StayAwake(true);
}

CUIInventoryUpgradeWnd::~CUIInventoryUpgradeWnd() { xr_delete(m_question); }

void CUIInventoryUpgradeWnd::Repair::Read(CUIXml& xml, pcstr path, CUIWindow* parent, CUIWindow* target)
{
    pane = UIHelper::CreateNormalWindow(xml, path, parent, false);
    if (!pane)
        return;
    string256 node;
    const auto has = [&](pcstr name)
    {
        strconcat(node, path, ":", name);
        return xml.NavigateToNode(node, 0) != nullptr;
    };
    if (has("wrench"))
    {
        wrench = UIHelper::CreateShape(xml, node, pane);
        whole = wrench->style->fill;
        broken = UIShape::ReadColor(xml, node, "broken", whole);
    }
    if (has("scale"))
        scale = UIHelper::CreateShape(xml, node, pane);
    if (has("percent"))
        percent = UIHelper::CreateStatic(xml, node, pane, false);
    if (has("btn_repair"))
    {
        button = UIHelper::Create3tButton(xml, node, pane, false);
        button->SetMessageTarget(target);
    }
}

void CUIInventoryUpgradeWnd::Repair::Show(const ui::BenchView& bench) const
{
    if (!pane)
        return;
    if (wrench)
        wrench->style.Edit().fill = bench.faults ? broken : whole;
    if (scale)
    {
        scale->Show(bench.condition >= 0);
        SUIShapeStyle& style = scale->style.Edit();
        style.fraction = float(_max(bench.condition, 0)) / 100.f;
        UITheme::Color(g_item_worn_from->ColorOf(bench.condition, 100).c_str(), style.fill);
    }
    if (percent)
    {
        percent->Show(bench.condition >= 0);
        string16 text;
        xr_sprintf(text, "%d %%", bench.condition);
        percent->SetText(text);
    }
    if (button)
        button->Enable(bench.repair);
}

bool CUIInventoryUpgradeWnd::Init()
{
    m_xml = std::make_unique<CUIXml>();
    CUIXml& xml = *m_xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "inventory_bench.xml", false) ||
        !xml.NavigateToNode("bench", 0))
        return false;
    CUIXmlInit::InitWindow(xml, "bench", 0, this);

    const auto window = [&](pcstr path, CUIWindow* parent)
    { return UIHelper::CreateNormalWindow(xml, path, parent, false); };
    const auto text = [&](pcstr path, CUIWindow* parent) { return UIHelper::CreateStatic(xml, path, parent, false); };
    const auto color = [&](pcstr path, pcstr attribute)
    { return UIShape::ReadColor(xml, path, attribute, 0xFFFFFFFF); };
    const auto picture = [&](pcstr path, CUIWindow* parent, int index = 0)
    {
        auto* const made = xr_new<CUIBenchPicture>();
        made->SetAutoDelete(true);
        parent->AttachChild(made);
        made->Init(xml, path, index, "pictures");
        return made;
    };

    m_open_pane = window("bench:open", this);
    if (m_open_pane)
    {
        const XML_NODE root = xml.GetLocalRoot(), open = xml.NavigateToNode("bench:open", 0);
        xml.SetLocalRoot(open);
        for (int i = 0, count = xml.GetNodesNum(open, "thing"); i < count; ++i)
        {
            // What may be laid here, only just seen.
            ui::BenchView outline;
            const pcstr section = xml.ReadAttrib("thing", i, "section", "");
            outline.item = ui::items().of_section(section).value_or(ui::ItemView{});
            picture("thing", m_open_pane, i)->Show(outline);
        }
        xml.SetLocalRoot(root);
    }
    m_plain_pane = window("bench:plain", this);
    if (m_plain_pane)
    {
        if (xml.NavigateToNode("bench:plain:picture", 0))
            m_plain_picture = picture("bench:plain:picture", m_plain_pane);
        m_plain_name = text("bench:plain:name", m_plain_pane);
        m_plain_work.Read(xml, "bench:plain:work", m_plain_pane, this);
    }

    m_thing_pane = window("bench:thing", this);
    if (m_thing_pane)
    {
        if (xml.NavigateToNode("bench:thing:picture", 0))
        {
            m_picture = picture("bench:thing:picture", m_thing_pane);
            m_picture_least = xml.ReadAttribFlt("bench:thing:picture", 0, "least");
            m_picture_room = xml.ReadAttribFlt("bench:thing:picture", 0, "room");
            m_picture_most = xml.ReadAttribFlt("bench:thing:picture", 0, "most");
            m_picture_top = m_picture->GetWndPos().y;
            m_picture_head = xml.ReadAttribFlt("bench:thing:picture", 0, "head", m_picture_top);
            m_picture_low = xml.ReadAttribFlt("bench:thing:picture", 0, "low");
        }
        m_name = text("bench:thing:name", m_thing_pane);
        m_rail = window("bench:thing:rail", m_thing_pane);
        m_rail_height = m_rail ? m_rail->GetHeight() : 0.f;
        if (xml.NavigateToNode("bench:thing:tree", 0))
        {
            m_tree = xr_new<CUIUpgradeTree>();
            m_tree->SetAutoDelete(true);
            m_thing_pane->AttachChild(m_tree);
            m_tree->Init(xml, "bench:thing:tree");
            m_tree->on_look = [this] { ShowLooked(); };
            m_tree->on_press = [this](const ui::UpgradeView& upgrade) { m_model.install(upgrade.id); };
        }
        if (xml.NavigateToNode("bench:thing:lamp", 0))
        {
            UIShape::Read(xml, "bench:thing:lamp", 0, m_lamp_on);
            m_lamp_looked = m_lamp_on;
            m_lamp_looked.fill = color("bench:thing:lamp", "looked");
            m_lamp_size = xml.ReadAttribFlt("bench:thing:lamp", 0, "size");
        }
    }

    m_work.Read(xml, "bench:work", this, this);
    if (xml.NavigateToNode("bench:card", 0))
    {
        m_card = xr_new<CUIUpgradeCard>();
        m_card->SetAutoDelete(true);
        AttachChild(m_card);
        m_card->Init(xml, "bench:card");
    }
    m_foot = window("bench:foot", this);
    if (m_foot)
    {
        m_price = text("bench:foot:price", m_foot);
        m_price_color = color("bench:foot:price", "enough");
        m_price_short = color("bench:foot:price", "short");
        m_install = UIHelper::Create3tButton(xml, "bench:foot:btn_install", m_foot, false);
        if (m_install)
            m_install->SetMessageTarget(this);
    }

    m_technician = window("bench:technician", this);
    if (m_technician)
    {
        m_portrait = text("bench:technician:portrait", m_technician);
        text("bench:technician:glass", m_technician);
        m_technician_name = text("bench:technician:name", m_technician);
        if (m_technician_name)
        {
            m_technician_name->SetEllipsis(true);
            m_name_room = m_technician_name->GetWidth();
        }
        m_faction = text("bench:technician:faction", m_technician);
        if (xml.NavigateToNode("bench:technician:attitude", 0))
        {
            m_attitude = UIHelper::CreateShape(xml, "bench:technician:attitude", m_technician);
            // by the order of ui::Attitude
            constexpr pcstr names[]{"none", "friend", "neutral", "enemy", "worst"};
            static_assert(std::size(names) == std::extent_v<decltype(m_attitudes)>);
            for (size_t i = 0; i < std::size(names); ++i)
                m_attitudes[i] = color("bench:technician:attitude", names[i]);
        }
    }
    m_whole_steel = window("bench:steel_whole", this);
    m_joined_steel = window("bench:steel_joined", this);

    ReadSchemes();
    m_binder.Bind(m_model.technician, [this](const ui::PersonView& technician) { ShowTechnician(technician); });
    m_binder.Watch(m_model.bench, [this] { ShowBench(); });
    m_binder.Watch(m_model.upgrades, [this] { ShowBench(); });
    m_binder.Bind(m_model.question,
        [this](const std::optional<ui::BenchQuestion>& question) { ShowQuestion(question); });
    return true;
}

// Both files of the schemes: a mod may have changed or added to either. The points are the same in the two.
void CUIInventoryUpgradeWnd::ReadSchemes()
{
    for (const pcstr name : {"inventory_upgrade.xml", "inventory_upgrade_16.xml"})
    {
        CUIXml xml;
        string_path file;
        strconcat(file, UI_PATH_DEFAULT_WITH_DELIMITER, name);
        if (!FS.exist(CONFIG_PATH, file) || !xml.XMLDocument::Load(CONFIG_PATH, file, false))
            continue;
        const XML_NODE templates = xml.NavigateToNode("templates", 0);
        const int count = templates ? xml.GetNodesNum(templates, "template") : 0;
        for (int i = 0; i < count; ++i)
        {
            const XML_NODE scheme = xml.NavigateToNode(templates, "template", i);
            const auto [it, fresh] = m_schemes.try_emplace(xml.ReadAttrib(scheme, "name", ""));
            if (!fresh)
                continue;
            const int columns = xml.GetNodesNum(scheme, "column");
            for (int c = 0; c < columns; ++c)
            {
                const XML_NODE column = xml.NavigateToNode(scheme, "column", c);
                const int cells = xml.GetNodesNum(column, "cell");
                for (int r = 0; r < cells; ++r)
                {
                    const XML_NODE cell = xml.NavigateToNode(column, "cell", r);
                    const Fvector2 at{xml.ReadAttribFlt(cell, "point_x"), xml.ReadAttribFlt(cell, "point_y")};
                    it->second.push_back({{c, r}, at});
                }
            }
        }
    }
}

void CUIInventoryUpgradeWnd::ShowTechnician(const ui::PersonView& technician)
{
    if (!m_technician)
        return;
    m_technician->Show(technician.id != ui::PersonView::Nobody);
    if (m_portrait && !technician.portrait.empty())
    {
        m_portrait->InitTexture(technician.portrait.c_str());
        m_portrait->SetStretchTexture(true);
        // The picture fills the place, and what does not fit of it is cut: at the sides evenly, of the height from
        // below.
        Frect piece = m_portrait->GetUIStaticItem().GetTextureRect();
        const float place = m_portrait->GetWidth() / UICore::get_current_kx() / _max(m_portrait->GetHeight(), 1.f);
        const float wide = piece.height() * place, high = piece.width() / place;
        if (wide < piece.width())
            piece.shrink((piece.width() - wide) * .5f, 0.f);
        else
            piece.rb.y = piece.lt.y + high;
        m_portrait->SetTextureRect(piece);
    }
    if (m_technician_name)
    {
        m_technician_name->SetTextST(technician.name.c_str());
        m_technician_name->AdjustWidthToText();
        m_technician_name->SetWidth(std::min(m_technician_name->GetWidth(), m_name_room));
    }
    if (m_attitude)
    {
        m_attitude->Show(technician.attitude != ui::Attitude::None);
        m_attitude->style.Edit().fill = m_attitudes[size_t(technician.attitude)];
        if (m_technician_name)
        {
            const float gap = m_attitude->GetWidth() * g_bench_technician_look->attitude_gap;
            const float end = m_technician_name->GetWndPos().x + m_technician_name->GetWidth();
            m_attitude->SetWndPos({end + gap, m_attitude->GetWndPos().y});
        }
    }
    if (m_faction)
    {
        m_faction->Show(!technician.faction_sign.empty());
        if (!technician.faction_sign.empty())
            m_faction->InitTexture(technician.faction_sign.c_str());
    }
}

void CUIInventoryUpgradeWnd::ShowBench()
{
    const ui::BenchView& bench = m_model.bench;
    const bool empty = bench.item.id == ui::ItemView::NoObject;
    const bool tree = !empty && !m_model.upgrades.Empty();
    const auto show = [](CUIWindow* window, bool status)
    {
        if (window)
            window->Show(status);
    };
    show(m_open_pane, empty);
    show(m_plain_pane, !empty && !tree);
    show(m_thing_pane, tree);
    show(m_work.pane, tree);
    show(m_card, tree);
    show(m_foot, tree);
    show(m_whole_steel, tree);
    show(m_joined_steel, !tree);

    const bool another = std::exchange(m_laid, bench.item.id) != bench.item.id;
    if (empty)
        return;
    if (!tree)
    {
        if (m_plain_name)
            m_plain_name->SetTextST(bench.item.name.c_str());
        if (m_plain_picture)
            m_plain_picture->Show(bench);
        m_plain_work.Show(bench);
        if (another)
            TakeFocus();
        return;
    }

    if (m_name)
        m_name->SetTextST(bench.item.name.c_str());
    m_work.Show(bench);
    if (!m_tree)
        return;
    m_tree->Show(m_model.upgrades, another);
    float most = m_picture_most, top = 0.f;
    if (m_picture)
    {
        // As high as a picture across the whole pane is, within the bounds. The name lies over an item's: it has free
        // corners.
        m_picture->Show(bench);
        top = m_picture->Large() ? m_picture_head : m_picture_top;
        const float across = m_picture->GetWidth() / UICore::get_current_kx() * m_picture->Proportions();
        most = clampr(across + top + m_picture_low, m_picture_room, m_picture_most);
    }
    const float height = m_tree->Arrange(m_thing_pane->GetHeight(), m_picture_least, most, m_rail_height);
    if (m_picture)
    {
        m_picture->SetWndPos({m_picture->GetWndPos().x, top});
        m_picture->SetHeight(height - top - m_picture_low);
    }
    if (m_rail)
        m_rail->SetWndPos({m_rail->GetWndPos().x, height});
    ShowLooked();
    if (another)
        TakeFocus();
}

// A thing was chosen with the gamepad: the next step is on the bench.
void CUIInventoryUpgradeWnd::TakeFocus() const
{
    if (!UI().Focus().Stepping())
        return;
    if (const CUIWindow* const entry = PadEntry())
        UI().Focus().SetFocused(entry);
}

void CUIInventoryUpgradeWnd::AddLamp(const ui::UpgradeView& upgrade, const SUIShapeStyle& style)
{
    const auto scheme = m_schemes.find(m_model.bench->scheme);
    if (!m_picture || !m_lamp_size || scheme == m_schemes.end())
        return;
    const auto point = std::ranges::find_if(scheme->second, [&](const Point& p)
    { return p.cell.x == upgrade.column && p.cell.y == upgrade.row; });
    if (point != scheme->second.end())
        m_lamps.push_back({m_picture->At(point->at), &style});
}

void CUIInventoryUpgradeWnd::ShowLooked()
{
    const ui::UpgradeView* const upgrade = m_tree ? m_tree->Looked() : nullptr;
    if (m_card)
        m_card->Show(upgrade);
    if (m_price)
    {
        m_price->Show(upgrade && upgrade->price);
        if (upgrade && upgrade->price)
        {
            m_price->SetTextST(ui::sum_words(*upgrade->price).c_str());
            m_price->SetTextColor(upgrade->affordable ? m_price_color : m_price_short);
        }
    }
    if (m_install)
    {
        m_install->Show(upgrade && upgrade->state != ui::UpgradeState::Installed);
        m_install->Enable(upgrade && upgrade->state == ui::UpgradeState::Free);
    }

    m_lamps.clear();
    if (upgrade)
    {
        m_tree->ForEachBefore([this](const ui::UpgradeView& before) { AddLamp(before, m_lamp_on); });
        AddLamp(*upgrade, upgrade->state == ui::UpgradeState::Installed ? m_lamp_on : m_lamp_looked);
    }
    Stale();
}

void CUIInventoryUpgradeWnd::ShowQuestion(const std::optional<ui::BenchQuestion>& question)
{
    if (!question)
    {
        if (m_question && m_question->IsShown())
            m_question->HideDialog();
        return;
    }
    if (!m_question)
    {
        if (!m_xml->NavigateToNode("question", 0))
        {
            // A layout without the question: the technician does what he is told.
            m_model.answer(!question->refusal);
            return;
        }
        m_question = xr_new<CUIBenchQuestion>(m_model);
        m_question->Init(*m_xml, "question");
    }
    m_question->Ask(*question);
    if (!m_question->IsShown())
        m_question->ShowDialog(false);
}

void CUIInventoryUpgradeWnd::SyncAccept()
{
    const CUIWindow* const focused = UI().Focus().GetFocused();
    const bool accept = m_install && focused && m_tree && (focused == m_install || focused->GetParent() == m_tree);
    if (accept == m_accept)
        return;
    m_accept = accept;
    m_install->SetAccelerator(accept ? int(kUI_ACCEPT) : -1, false, 0);
    m_install->Stale();
}

void CUIInventoryUpgradeWnd::Show(bool status)
{
    inherited::Show(status);
    if (status)
        m_binder.Forget();
    else if (m_question && m_question->IsShown())
        m_question->HideDialog();
}

void CUIInventoryUpgradeWnd::Update()
{
    m_binder.Show(m_model);
    inherited::Update();
    SyncAccept();
}

void CUIInventoryUpgradeWnd::Draw()
{
    inherited::Draw();
    if (m_lamps.empty() || !m_picture || !m_thing_pane->IsShown())
        return;
    const Frect& picture = m_picture->AbsoluteRect();
    const float kx = UICore::get_current_kx();
    for (const Lamp& lamp : m_lamps)
    {
        const float x = picture.lt.x + lamp.at.x, y = picture.lt.y + lamp.at.y, half = m_lamp_size * .5f;
        UIShape::Draw(Frect().set(x - half * kx, y - half, x + half * kx, y + half), *lamp.style);
    }
}

bool CUIInventoryUpgradeWnd::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    const bool wheel = mouse_action == WINDOW_MOUSE_WHEEL_UP || mouse_action == WINDOW_MOUSE_WHEEL_DOWN;
    return wheel && m_card && m_card->Turn(mouse_action == WINDOW_MOUSE_WHEEL_UP ? -1 : 1);
}

// The words of the card go first, wherever the focus is: a high tree goes after the focus by itself.
bool CUIInventoryUpgradeWnd::ScrollAt(const Fvector2& at, const float by)
{
    if (UI().Focus().Stepping() && m_card && m_card->Read(by))
        return true;
    return inherited::ScrollAt(at, by) || (m_card && m_card->Read(by));
}

void CUIInventoryUpgradeWnd::SendMessage(CUIWindow* window, s16 msg, void* data)
{
    if (msg != BUTTON_CLICKED)
        inherited::SendMessage(window, msg, data);
    else if (window == m_install)
        Install();
    else if (window == m_work.button || window == m_plain_work.button)
        m_model.repair();
    else
        inherited::SendMessage(window, msg, data);
}

void CUIInventoryUpgradeWnd::Install()
{
    const ui::UpgradeView* const upgrade = m_tree && !m_model.upgrades.Empty() ? m_tree->Looked() : nullptr;
    if (upgrade)
        m_model.install(upgrade->id);
}

CUIWindow* CUIInventoryUpgradeWnd::PadEntry() const
{
    if (m_thing_pane && m_thing_pane->IsShown() && m_tree)
        return m_tree->LookedNode();
    const CUI3tButton* const repair = m_plain_work.button;
    return m_plain_pane && m_plain_pane->IsShown() && repair && repair->IsEnabled() ? m_plain_work.button : nullptr;
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuTools.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct BagToolsLook
{
    float size, spacing, gap, margin, sort_mode_width, lift, gap_below, glyph_inset, arrow;
    shared_str button_picture;
    void Read(const Tuning::Section& in)
    {
        in(size, "size");
        in(spacing, "spacing");
        in(gap, "gap");
        in(margin, "margin");
        in(sort_mode_width, "sort_mode_width");
        in(lift, "lift");
        in(gap_below, "gap_below");
        in(glyph_inset, "glyph_inset");
        in(arrow, "arrow");
        in(button_picture, "button_picture");
    }
};
const Tuning::Table<BagToolsLook> g_bag_tools_look{"engine_bag_tools"};
} // namespace

// A square button of the row: the pictogram takes the colour of its state.
class CUIToolButton final : public CUI3tButton
{
    using inherited = CUI3tButton;

public:
    // Lit: the filter in force, the window that is open. The press itself does not switch it.
    UIShown<bool> lit{this};
    CUIStatic* glyph{};
    u32 colors[SUIShapeSkin::Count]{};

    pcstr GetDebugType() override { return "CUIToolButton"; }

protected:
    u8 ShapeLook() const override { return lit && IsEnabled() ? u8(SUIShapeSkin::Checked) : inherited::ShapeLook(); }

    void Restate() override
    {
        inherited::Restate();
        // the three-texture looks of older layouts have no state for a button that is lit: the pressed one says it
        if (lit && IsEnabled() && m_background)
            m_background->SetCurrentState(S_Touched);
        if (glyph)
            glyph->SetTextureColor(colors[ShapeLook()]);
    }
};

namespace
{
constexpr pcstr tools_root = "inventory_tools";
constexpr EInventoryPane every_pane[] = {EInventoryPane::Actor, EInventoryPane::Loot, EInventoryPane::Trader};

// The colour of a pictogram in every look of its button: glyph_color* of the layout, else the one the button's look
// gives its caption.
void read_glyph_colors(CUIXml& xml, const SUIShapeSkin* skin, u32 (&colors)[SUIShapeSkin::Count])
{
    constexpr std::pair<pcstr, SUIShapeSkin::Look> nodes[] = {{"glyph_color", SUIShapeSkin::Normal},
        {"glyph_color_hover", SUIShapeSkin::Highlight}, {"glyph_color_active", SUIShapeSkin::Pushed},
        {"glyph_color_active", SUIShapeSkin::Checked}, {"glyph_color_disabled", SUIShapeSkin::Disabled}};
    for (const auto& [node, look] : nodes)
    {
        u32 color = 0xFFFFFFFF;
        if (skin && (skin->HasText(look) || skin->HasText(SUIShapeSkin::Normal)))
            color = skin->text[look];
        string128 path;
        strconcat(path, tools_root, ":", node);
        if (xml.NavigateToNode(path, 0))
        {
            color = UIShape::ParseColor(
                xml.ReadAttrib(path, 0, "value", nullptr), CUIXmlInit::GetColor(xml, path, 0, color));
        }
        colors[look] = color;
    }
}

bool inside(const CUIWindow* window, const CUIWindow* outer)
{
    for (; window; window = window->GetParent())
    {
        if (window == outer)
            return true;
    }
    return false;
}
} // namespace

CUIInventoryToolbar::CUIInventoryToolbar(EInventoryPane pane, CUIDragDropListEx* list)
    : CUIWindow("inventory_tools"), m_pane(pane), m_list(list)
{
}

xr_vector<CUIInventoryToolbar::SActionNode> CUIInventoryToolbar::ReadActions(CUIXml& xml) const
{
    // panes="actor,loot,trader", the player's alone by default. Read under the row's node: the index of a path counts
    // its first node, not its last.
    constexpr pcstr pane_names[] = {"actor", "loot", "trader"};
    static_assert(std::size(pane_names) == size_t(EInventoryPane::Count));

    xr_vector<SActionNode> actions;
    const XML_NODE tools = xml.NavigateToNode(tools_root, 0);
    for (int i = 0, n = xml.GetNodesNum(tools, "action"); i < n; ++i)
    {
        string256 panes;
        xr_strcpy(panes, xml.ReadAttrib(tools, "action", i, "panes", "actor"));
        string64 name;
        bool here = false;
        for (int k = 0, count = _GetItemCount(panes); k < count && !here; ++k)
            here = 0 == xr_stricmp(_Trim(_GetItem(panes, k, name)), pane_names[size_t(m_pane)]);
        if (here)
        {
            const auto attribute = [&](pcstr of) { return shared_str(xml.ReadAttrib(tools, "action", i, of, "")); };
            actions.push_back({attribute("action"), attribute("glyph"), attribute("hint"), attribute("instead_of")});
        }
    }
    return actions;
}

bool CUIInventoryToolbar::Init(CUIXml& xml)
{
    if (!m_list || !xml.NavigateToNode(tools_root, 0))
        return false;

    const auto number = [&](pcstr name, float usual) { return xml.ReadAttribFlt(tools_root, 0, name, usual); };
    const float size = number("size", g_bag_tools_look->size);
    const float spacing = number("spacing", g_bag_tools_look->spacing);
    const float gap = number("gap", g_bag_tools_look->gap);
    const float sign = number("sign", 0.f);
    const float sign_gap = number("sign_gap", 0.f);
    const float margin = number("margin", g_bag_tools_look->margin);
    const float overhang = number("overhang", 0.f);
    const bool centred = 0 == xr_strcmp(xml.ReadAttrib(tools_root, 0, "filters", "left"), "center");
    // the list of orders beside the sort button; 0 leaves it out
    const float mode_width = xml.NavigateToNode("inventory_tools:sort_mode", 0) ?
        xml.ReadAttribFlt("inventory_tools:sort_mode", 0, "width", g_bag_tools_look->sort_mode_width) : 0.f;

    const Fvector2 list_pos = m_list->GetWndPos();
    const Fvector2 list_size = m_list->GetWndSize();
    const float row = float(m_list->CellSize().y + m_list->CellsSpacing().y);
    if (row < 1.f || size < 1.f)
        return false;

    xr_vector<SActionNode> nodes = ReadActions(xml);

    // Square on the screen: a widescreen layout is squeezed horizontally. Where the row does not fit its grid with one
    // act at its end, all of it shrinks together.
    const float kx = UI().get_current_kx();
    constexpr size_t filters = size_t(EItemCategory::Count);
    // As wide as the cells: the scroll bar behind the last column is not under the row.
    const float cells = float(m_list->CellsCapacity().x * (m_list->CellSize().x + m_list->CellsSpacing().x));
    const float across = cells > 0.f ? std::min(cells, list_size.x) : list_size.x;
    const float room = across / kx + 2.f * overhang;
    const float signs = sign > 0.f ? sign + sign_gap : 0.f;
    const float left = size + (mode_width > 0.f ? spacing + mode_width : 0.f) + gap + signs;
    const float filters_width = filters * (size + spacing) - spacing;
    const float least = left + filters_width + signs + (nodes.empty() ? 0.f : spacing + size);
    const float fit = std::min(1.f, room / least);

    m_size = size * fit;
    m_step = (size + spacing) * fit;
    m_filters_width = filters_width * fit;
    m_filters_at = std::max(left * fit, centred ? (room - m_filters_width) * 0.5f : 0.f);
    m_sign = sign * fit;
    m_sign_gap = sign_gap * fit;

    const float gap_between = m_step - m_size;
    const float acts_from = m_filters_at + m_filters_width + signs * fit + gap_between;
    const size_t first_row = size_t(std::max(iFloor((room - acts_from + gap_between) / m_step + EPS_L), 0));

    // Two acts share a place only where there is none for each, and where the other is in this row at all.
    for (SActionNode& node : nodes)
    {
        const auto keeps_a_place = [&](const SActionNode& other)
        { return other.action == node.instead_of && !other.instead_of.size(); };
        if (nodes.size() <= first_row || std::ranges::none_of(nodes, keeps_a_place))
            node.instead_of = nullptr;
    }
    const size_t placed = std::ranges::count_if(nodes, [](const SActionNode& node) { return !node.instead_of.size(); });

    // The acts that do not fit beside the filters stand in rows under them.
    const size_t per_row = size_t(std::max(iFloor((room + gap_between) / m_step + EPS_L), 1));
    const size_t more = placed > first_row ? (placed - first_row + per_row - 1) / per_row : 0;
    const float height = float(1 + more) * m_step - gap_between;

    // The row rises into the free space above the grid by up to `lift`, never onto a window that ends above the grid.
    // Windows reaching across the grid's top edge are not in the way.
    float ceiling = -flt_max;
    if (CUIWindow* parent = m_list->GetParent())
    {
        for (const CUIWindow* w : parent->GetChildWndList())
        {
            if (w == m_list)
                continue;
            const Frect r = w->GetWndRect();
            const bool beside = r.rb.x <= list_pos.x || r.lt.x >= list_pos.x + list_size.x;
            if (!beside && r.rb.y <= list_pos.y + EPS_L)
                ceiling = std::max(ceiling, r.rb.y);
        }
    }
    const float top = std::max(list_pos.y - number("lift", g_bag_tools_look->lift), ceiling + margin);

    // The grid starts under the buttons and keeps whole rows of cells.
    const float grid_top = std::max(list_pos.y, top + height + number("gap_below", g_bag_tools_look->gap_below));
    const int rows_before = iFloor(list_size.y / row + EPS_L);
    const int rows_after = iFloor((list_pos.y + list_size.y - grid_top) / row + EPS_L);
    if (rows_after < 1)
        return false;
    m_list->InitDragDropList({list_pos.x, grid_top}, {list_size.x, rows_after * row});
    const Ivector2 capacity = m_list->CellsCapacity();
    const int lost = rows_before - rows_after;
    if (m_list->IsAutoGrow() && !m_list->ItemsCount() && lost > 0 && capacity.y > lost)
        m_list->SetStartCellsCapacity({capacity.x, capacity.y - lost});

    SetWndPos({list_pos.x - overhang * kx, top});
    SetWndSize({room * kx, height});

    constexpr pcstr sort_hints[] = {"hint_actor", "hint_loot", "hint_trader"};
    static_assert(std::size(sort_hints) == size_t(EInventoryPane::Count));
    m_sort = AddButton(xml, xml.ReadAttrib("inventory_tools:sort", 0, "glyph", nullptr),
        xml.ReadAttrib("inventory_tools:sort", 0, sort_hints[size_t(m_pane)], ""));
    if (mode_width > 0.f)
        InitSortModes(xml, {mode_width * fit * kx, m_size});

    constexpr pcstr filter_nodes[] = {"filter_all", "filter_weapons", "filter_armour", "filter_food", "filter_medicine",
        "filter_artefacts", "filter_misc"};
    static_assert(std::size(filter_nodes) == filters);
    for (size_t i = 0; i < filters; ++i)
    {
        string128 path;
        strconcat(path, tools_root, ":", filter_nodes[i]);
        m_filters[i] = AddButton(xml, xml.ReadAttrib(path, 0, "glyph", nullptr), xml.ReadAttrib(path, 0, "hint", ""));
    }

    // Flush with the right edge of the row, the first node rightmost.
    for (size_t place = 0; const SActionNode& node : nodes)
    {
        if (node.instead_of.size())
            continue;
        const bool beside_filters = place < first_row;
        const size_t rest = place - (beside_filters ? 0 : first_row);
        const size_t column = beside_filters ? place : rest % per_row;
        const size_t line = beside_filters ? 0 : 1 + rest / per_row;
        CUIToolButton* button = AddButton(xml, node.glyph.c_str(), node.hint.c_str());
        button->SetWndPos({(room - float(column + 1) * m_step + gap_between) * kx, float(line) * m_step});
        m_actions.push_back({button, nullptr, node.action});
        ++place;
    }
    for (const SActionNode& node : nodes)
    {
        if (!node.instead_of.size())
            continue;
        CUIToolButton* other = std::ranges::find(m_actions, node.instead_of, &SAction::action)->button;
        CUIToolButton* button = AddButton(xml, node.glyph.c_str(), node.hint.c_str());
        button->SetWndPos(other->GetWndPos());
        button->Show(false);
        m_actions.push_back({button, other, node.action});
    }

    for (SAction& action : m_actions)
        action.at = action.button->GetWndPos();
    m_row = GetWndRect();
    Arrange();
    SetActiveFilter(EItemCategory::All);
    return true;
}

void CUIInventoryToolbar::InitSortModes(CUIXml& xml, const Fvector2& size)
{
    constexpr pcstr node = "inventory_tools:sort_mode";
    constexpr pcstr caption_node = "inventory_tools:sort_mode:text";
    constexpr pcstr row_node = "inventory_tools:sort_mode:row";

    m_mode = xr_new<CUIComboBox>();
    m_mode->SetAutoDelete(true);
    AttachChild(m_mode);
    m_mode->SetWndSize(size);
    m_mode->SetListLength(int(EInventorySort::Count));
    m_mode->InitComboBox({}, size.x);

    // Without a caption of its own the plate shows its arrow alone, and the rows say what their font is.
    const bool captioned = xml.NavigateToNode(caption_node, 0) != nullptr;
    const pcstr words = captioned ? caption_node : "inventory_tools:sort_mode:row:text";
    if (xml.NavigateToNode(words, 0))
    {
        CUIStatic caption{"caption"};
        CUIXmlInit::InitText(xml, words, 0, caption.TextItemControl());
        m_mode->SetFont(caption.TextItemControl()->GetFont());
        m_mode->SetTextColor(caption.TextItemControl()->GetTextColor());
    }
    m_mode->SetArrowOnly(!captioned);

    const auto field = UIShape::ReadSkin(xml, node, 0);
    const auto list = UIShape::ReadSkin(xml, "inventory_tools:sort_mode:list", 0);
    const auto row = UIShape::ReadSkin(xml, row_node, 0);
    const SUIShapeSkin* button = field ? field.get() : UITheme::Skin("tool_button");
    const SUIShapeSkin* menu = list ? list.get() : UITheme::Skin("menu");
    const SUIShapeSkin* rows = row ? row.get() : UITheme::Skin("menu_row");
    SUIShapeStyle arrow;
    arrow.kind = SUIShapeStyle::Kind::Chevron;
    arrow.border = g_bag_tools_look->arrow;
    if (button && menu && rows)
        m_mode->SetLooks(*button, menu->looks[SUIShapeSkin::Normal], *rows, arrow);

    m_mode_hint = xml.ReadAttrib(node, 0, "hint", "");

    for (int i = 0; i < int(EInventorySort::Count); ++i)
        m_mode->AddItem_(StringTable().translate(inventory_tools::sort_mode_caption(EInventorySort(i))).c_str(), i);
    SyncSortMode();
}

CUIToolButton* CUIInventoryToolbar::AddButton(CUIXml& xml, pcstr glyph, pcstr hint)
{
    auto* button = xr_new<CUIToolButton>();
    button->SetAutoDelete(true);
    AttachChild(button);
    const Fvector2 size{m_size * UI().get_current_kx(), m_size};
    button->InitButton({}, size);
    // the look of every button: a shape (inventory_tools:button), or the old 3t texture
    auto skin = UIShape::ReadSkin(xml, "inventory_tools:button", 0);
    read_glyph_colors(xml, skin.get(), button->colors);
    if (skin)
        button->SetShapeSkin(std::move(skin));
    else
        button->InitTexture(xml.Read("inventory_tools:button_texture", 0, g_bag_tools_look->button_picture.c_str()), false);
    button->m_hint_text = hint;

    if (!glyph || !glyph[0])
        return button;

    const float inset = xml.ReadAttribFlt(tools_root, 0, "glyph_inset", g_bag_tools_look->glyph_inset);
    auto* icon = xr_new<CUIStatic>("glyph");
    icon->SetAutoDelete(true);
    button->AttachChild(icon);
    icon->SetWndPos({size.x * inset, size.y * inset});
    icon->SetWndSize({size.x * (1.f - 2.f * inset), size.y * (1.f - 2.f * inset)});

    // A pictogram the shader draws (UIShapeStyle.h), white so that the state's colour tints it; any other name is a
    // white mask texture, the way mods made their glyphs before.
    SUIShapeStyle::Kind kind;
    if (UIShape::FindKind(glyph, kind))
    {
        auto look = UIShape::ReadSkin(xml, "inventory_tools:glyph", 0);
        if (!look)
        {
            look = std::make_unique<SUIShapeSkin>();
            look->looks[SUIShapeSkin::Normal].fill = 0xFFFFFFFF;
        }
        look->looks[SUIShapeSkin::Normal].kind = kind;
        icon->SetShapeSkin(std::move(look));
    }
    else
    {
        icon->InitTexture(glyph, false);
        icon->SetStretchTexture(true);
    }
    // Clicks belong to the button.
    icon->Enable(false);
    button->glyph = icon;
    return button;
}

void CUIInventoryToolbar::Arrange()
{
    const float kx = UI().get_current_kx();
    m_sort->Show(m_sort_shown);
    m_sort->SetWndPos({});
    if (m_mode)
    {
        m_mode->Show(m_sort_shown);
        m_mode->SetWndPos({m_step * kx, 0.f});
    }
    SetWndRect(m_fold.value_or(m_row));
    if (m_fold)
    {
        const int per_row = std::max(iFloor((m_fold->width() / kx + m_step - m_size) / m_step + EPS_L), 1);
        int place = 0;
        const auto put = [&](CUIToolButton* button)
        {
            button->SetWndPos({float(place % per_row) * m_step * kx, float(place / per_row) * m_step});
            ++place;
        };
        std::ranges::for_each(m_filters, put);
        for (const SAction& action : m_actions)
        {
            if (action.instead_of)
                action.button->SetWndPos(action.instead_of->GetWndPos());
            else
                put(action.button);
        }
        return;
    }

    // Flush with the left edge of the row where there is nothing before them.
    const float from = m_sort_shown ? m_filters_at : 0.f;
    for (size_t i = 0; i < std::size(m_filters); ++i)
        m_filters[i]->SetWndPos({(from + float(i) * m_step) * kx, 0.f});
    for (const SAction& action : m_actions)
        action.button->SetWndPos(action.at);
}

void CUIInventoryToolbar::Fold(const std::optional<Frect>& place)
{
    m_fold = place;
    Arrange();
}

void CUIInventoryToolbar::Draw()
{
    inherited::Draw();
    if (!m_turned || !m_sort_shown || m_sign <= 0.f || !UIPadGlyph::InUse())
        return;
    const float kx = UI().get_current_kx();
    Fvector2 at;
    GetAbsolutePos(at);
    const float y = at.y + m_size * 0.5f;
    const float before = m_filters_at - m_sign_gap - m_sign * 0.5f;
    const float after = m_filters_at + m_filters_width + m_sign_gap + m_sign * 0.5f;
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_PREV, 2), {at.x + before * kx, y}, m_sign);
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_NEXT, 2), {at.x + after * kx, y}, m_sign);

    // Beside the sorting, where the row has room for one more.
    const float sorting = (m_mode ? m_step + m_mode->GetWidth() / kx : m_size) + m_sign_gap + m_sign * 0.5f;
    const int sort = inventory_hotkeys::pad_button_of_action("sort");
    if (sort && sorting + m_sign <= before)
        UIPadGlyph::Draw(sort, {at.x + sorting * kx, y}, m_sign);
}

void CUIInventoryToolbar::SetTurned(bool turned) { Change(m_turned, turned); }

void CUIInventoryToolbar::ShowSort(bool show)
{
    if (!Change(m_sort_shown, show))
        return;
    if (!show)
        CloseSortModes();
    Arrange();
}

bool CUIInventoryToolbar::SortModesShown() const { return m_mode && m_mode->IsOpen(); }

void CUIInventoryToolbar::CloseSortModes()
{
    if (SortModesShown())
        CUIComboBox::CloseOpenList();
}

void CUIInventoryToolbar::SyncSortMode()
{
    const EInventorySort mode = inventory_tools::sort_mode();
    if (!m_mode || m_synced_mode == mode)
        return;
    m_synced_mode = mode;
    m_mode->SetItemToken(int(mode));

    // The plate shows no words: which order it is, its hint says.
    xr_string hint = StringTable().translate(m_mode_hint).c_str();
    if (const shared_str order = StringTable().translate(inventory_tools::sort_mode_caption(mode)); order.size())
        hint.append(hint.empty() ? "" : ": ").append(order.c_str());
    m_mode->SetHint(hint.c_str());
}

const shared_str* CUIInventoryToolbar::ActionOf(const CUIWindow* button) const
{
    const auto it = std::ranges::find_if(m_actions, [&](const SAction& action) { return action.button == button; });
    return it != m_actions.end() ? &it->action : nullptr;
}

void CUIInventoryToolbar::EnableAction(pcstr name, bool enable)
{
    for (const SAction& action : m_actions)
    {
        if (action.action != name || action.button->IsEnabled() == enable)
            continue;
        action.button->SetButtonState(CUIButton::BUTTON_NORMAL);
        if (action.instead_of)
        {
            action.button->Show(enable);
            action.instead_of->Show(!enable);
        }
        else
            action.button->Enable(enable);
    }
}

void CUIInventoryToolbar::CheckAction(pcstr name, bool on)
{
    for (const SAction& action : m_actions)
    {
        if (action.action == name)
            action.button->lit = on;
    }
}

void CUIInventoryToolbar::SetActiveFilter(EItemCategory category)
{
    for (size_t i = 0; i < std::size(m_filters); ++i)
        m_filters[i]->lit = i == size_t(category);
}

// =================================================================================================
// The actor menu's side of the row

void CUIActorMenu::InitInventoryTools()
{
    // The bumpers of the gamepad turn the filters whatever stands in its focus.
    AddInput({.action = kUI_TAB_PREV, .with = kUI_TAB_NEXT, .act = [this](int way) { TurnPages(way); }});

    // a mod's hotkeys are read again with the interface
    inventory_hotkeys::reset();

    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu_tools.xml", false))
        return;

    // The inventory and the loot window share the player's bag.
    const std::pair<EInventoryPane, eActorMenuListType> panes[] = {
        {EInventoryPane::Actor, eInventoryBagList},
        {EInventoryPane::Actor, eTradeActorBagList},
        {EInventoryPane::Loot, eSearchLootBagList},
        {EInventoryPane::Trader, eTradePartnerBagList},
    };
    const CUIWndCallback::void_function on_click = MakeDelegate<&CUIActorMenu::OnInventoryToolClicked>(this);
    for (const auto& [pane, id] : panes)
    {
        CUIDragDropListEx* list = m_pLists[id];
        if (!list)
            continue;

        auto* toolbar = xr_new<CUIInventoryToolbar>(pane, list);
        if (!toolbar->Init(xml))
        {
            xr_delete(toolbar);
            continue;
        }

        // The hint names the key that does the same.
        const auto name_key = [](CUIToolButton* button, const shared_str& action)
        {
            const xr_string keys = inventory_hotkeys::keys_of_action(action);
            if (keys.empty())
                return;
            const STRING_VALUE words = StringTable().translate(button->m_hint_text);
            button->m_hint_text = xr_string(words.c_str()).append(" (").append(keys).append(")").c_str();
        };
        RegisterCallback(toolbar->SortButton(), BUTTON_CLICKED, on_click);
        name_key(toolbar->SortButton(), "sort");
        for (size_t i = 0; i < size_t(EItemCategory::Count); ++i)
            RegisterCallback(toolbar->FilterButton(EItemCategory(i)), BUTTON_CLICKED, on_click);
        if (toolbar->SortModeCombo())
            RegisterCallback(toolbar->SortModeCombo(), LIST_ITEM_SELECT, on_click);
        for (const CUIInventoryToolbar::SAction& action : toolbar->Actions())
        {
            RegisterCallback(action.button, BUTTON_CLICKED, on_click);
            name_key(action.button, action.action);
        }

        toolbar->Show(false);
        toolbar->SetAutoDelete(true);
        list->GetParent()->AttachChild(toolbar);
        m_inventory_tools.push_back(toolbar);
    }
}

CUIDragDropListEx* CUIActorMenu::GetInventoryPaneList(EInventoryPane pane)
{
    switch (m_currMenuMode)
    {
    case mmInventory:
    case mmUpgrade: return pane == EInventoryPane::Actor ? m_pLists[eInventoryBagList] : nullptr;
    case mmTrade:
        if (pane == EInventoryPane::Actor)
            return m_pLists[eTradeActorBagList];
        return pane == EInventoryPane::Trader ? m_pLists[eTradePartnerBagList] : nullptr;
    case mmDeadBodySearch:
        if (pane == EInventoryPane::Actor)
            return m_pLists[eSearchLootActorBagList];
        return pane == EInventoryPane::Loot ? m_pLists[eSearchLootBagList] : nullptr;
    default: return nullptr;
    }
}

bool CUIActorMenu::PaneOfList(CUIDragDropListEx* list, EInventoryPane& pane)
{
    const auto it = std::ranges::find(every_pane, list, [this](EInventoryPane p) { return GetInventoryPaneList(p); });
    if (!list || it == std::end(every_pane))
        return false;
    pane = *it;
    return true;
}

bool CUIActorMenu::FocusedPane(EInventoryPane& pane)
{
    const CUIWindow* focused = UI().Focus().GetFocused();
    if (!focused)
        return false;
    const auto it = std::ranges::find_if(m_inventory_tools, [&](const CUIInventoryToolbar* toolbar)
        { return toolbar->IsShown() && (inside(focused, toolbar) || inside(focused, toolbar->List())); });
    if (it != m_inventory_tools.end())
    {
        pane = (*it)->Pane();
        return true;
    }
    // What is worn or lies on the table goes with the bag of its side.
    CUIDragDropListEx* const list = FocusedList();
    if (!list)
        return false;
    const EInventoryPane other = m_currMenuMode == mmTrade ? EInventoryPane::Trader : EInventoryPane::Loot;
    pane = OfOtherSide(list) ? other : EInventoryPane::Actor;
    return true;
}

void CUIActorMenu::SyncInventoryTools()
{
    FocusedPane(m_turned_pane);
    if (!GetInventoryPaneList(m_turned_pane))
        m_turned_pane = EInventoryPane::Actor;

    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
    {
        const bool shown = GetInventoryPaneList(toolbar->Pane()) == toolbar->List() && toolbar->List()->IsShown();
        if (toolbar->IsShown() != shown)
            toolbar->Show(shown);
        if (!shown)
            toolbar->CloseSortModes();
        toolbar->ShowSort(m_currMenuMode != mmUpgrade);
        toolbar->SetTurned(toolbar->Pane() == m_turned_pane);
        toolbar->SyncSortMode(); // an order set from the console shows too
    }
}

bool CUIActorMenu::CloseSortModes()
{
    bool closed = false;
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
    {
        closed |= toolbar->SortModesShown();
        toolbar->CloseSortModes();
    }
    return closed;
}

void CUIActorMenu::SetSortMode(EInventorySort mode)
{
    inventory_tools::set_sort_mode(mode);
    CloseSortModes();
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
        toolbar->SyncSortMode();

    // Every grid on screen takes the new order at once; the upgrade window keeps its target cell.
    if (m_currMenuMode == mmUpgrade || CUIDragDropListEx::m_drag_item)
        return;
    for (const EInventoryPane pane : every_pane)
        RefillInventoryPane(pane);
    PlaySnd(eItemToRuck);
}

void CUIActorMenu::ResetInventoryTools()
{
    m_tools_settled = ui::inventory_tools().settled;
    m_turned_pane = EInventoryPane::Actor;
    if (m_item_filter != EItemCategory::All)
        SetItemFilter(EItemCategory::All);
}

void CUIActorMenu::OnInventoryToolClicked(CUIWindow* w, void*)
{
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
    {
        if (const shared_str* action = toolbar->ActionOf(w))
        {
            CloseSortModes();
            RunWindowAction(*action, nullptr);
            return;
        }
        if (w == toolbar->SortButton())
        {
            CloseSortModes();
            SortInventoryPane(toolbar->Pane());
            return;
        }
        if (w && w == toolbar->SortModeCombo())
        {
            SetSortMode(EInventorySort(toolbar->SortModeCombo()->CurrentID()));
            return;
        }
        for (size_t i = 0; i < size_t(EItemCategory::Count); ++i)
        {
            const EItemCategory category = EItemCategory(i);
            if (w != toolbar->FilterButton(category))
                continue;
            // The active filter pressed again lets everything back.
            SetItemFilter(category == m_item_filter ? EItemCategory::All : category);
            return;
        }
    }
}

bool CUIActorMenu::CellPassesItemFilter(CUICellItem* itm)
{
    return EItemCategory(itm->view().category) == m_item_filter;
}

void CUIActorMenu::SetItemFilter(EItemCategory category)
{
    if (category >= EItemCategory::Count)
        category = EItemCategory::All;
    m_item_filter = category;

    // A selection that stays on screen stays selected (the upgrade target among them); only a cell about to leave the
    // grid lets it go.
    if (m_pCurrentCellItem && category != EItemCategory::All && !CellPassesItemFilter(m_pCurrentCellItem))
        SetCurrentItem(nullptr);

    const CUIDragDropListEx::CELL_FILTER filter = category == EItemCategory::All ?
        CUIDragDropListEx::CELL_FILTER() :
        MakeDelegate<&CUIActorMenu::CellPassesItemFilter>(this);

    // Every grid of every window; the slots, the belt and the quick slots are never filtered.
    for (const eActorMenuListType id : {eInventoryBagList, eTradeActorBagList, eTradeActorList, eTradePartnerBagList,
             eTradePartnerList, eSearchLootBagList})
    {
        if (m_pLists[id])
            m_pLists[id]->SetCellFilter(filter);
    }

    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
        toolbar->SetActiveFilter(category);
}

void CUIActorMenu::StepItemFilter(int way)
{
    constexpr int count = int(EItemCategory::Count);
    SetItemFilter(EItemCategory((int(m_item_filter) + way + count) % count));
}

void CUIActorMenu::TurnPages(int way)
{
    if (m_currMenuMode == mmUpgrade)
        StepUpgradeItem(way);
    else if (!GridsCovered())
        StepItemFilter(way);
}

bool CUIActorMenu::SortInventoryPane(EInventoryPane pane)
{
    // The upgrade window holds a pointer to its target cell; a rebuilt grid would drop it.
    if (!GetInventoryPaneList(pane) || m_currMenuMode == mmUpgrade || CUIDragDropListEx::m_drag_item)
        return false;
    SetCurrentItem(nullptr);
    if (ui::inventory_tools().repack(pane))
        return false;
    // Laid out now without the things that leave, and once more when the new stacks have come.
    RefillInventoryPane(pane);
    PlaySnd(eItemToRuck);
    return true;
}

void CUIActorMenu::UpdatePendingSort()
{
    ui::InventoryTools& tools = ui::inventory_tools();
    tools.Refresh();
    // Rebuilding a grid would pull the cell from under a thing being dragged.
    if (tools.settled == m_tools_settled || CUIDragDropListEx::m_drag_item)
        return;
    m_tools_settled = tools.settled;
    ui::inventory().Refresh();
    for (const EInventoryPane pane : every_pane)
        RefillInventoryPane(pane);
}

void CUIActorMenu::RefillInventoryPane(EInventoryPane pane)
{
    CUIDragDropListEx* list = GetInventoryPaneList(pane);
    if (!list || m_currMenuMode == mmUpgrade)
        return;

    SetCurrentItem(nullptr);
    xr_vector<ui::ItemView> items = PaneItems(pane);
    inventory_tools::sort_items(items);
    list->ClearAll(true);
    list->Show(items);
}

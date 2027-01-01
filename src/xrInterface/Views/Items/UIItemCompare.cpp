// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIItemCompare.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Stage/PadStage.h"

#include "xrInterface/Stage/UIHintStrip.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Items/UIItemScales.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr pcstr compare_node = "compare_window";
constexpr pcstr purpose_tabs[] = {"use", "sale"}; // as ui::ComparePurpose

// configs\engine\item_look.ltx
struct BesideLook
{
    int rows;

    void Read(const Tuning::Section& in) { in(rows, "rows", 1); }
};
const Tuning::Table<BesideLook> g_beside_look{"engine_item_look_beside"};
} // namespace

// What columns and rows are made of. The windows are never shown: those of a row and a column are made after them.
struct SCompareLooks
{
    CUIWindow* picture{};
    CUIStatic *name{}, *name_narrow{}, *label{}, *label_lit{}, *label_quiet{}, *value{}, *points{};
    CUIShape *score{}, *bar{};
    std::unique_ptr<SUIShapeSkin> row_skin;
    Frect row{}; // its place in the list
    float gap{}, gap_narrow{}, narrow{}; // at the sides of what stands in a column; a column that narrow takes the other
    u32 best{0xFFFFFFFF};

    [[nodiscard]] float Gap(const float column) const { return column > narrow ? gap : gap_narrow; }

    // A scale from `left` to `right` and its number after it, as high as they are drawn; a narrow column has the number alone.
    void Stand(CUIShape& scale, const CUIShape& scale_look, CUIStatic& number, const CUIStatic& number_look, const float left, const float right,
        const float column, const bool scaled) const
    {
        const bool both = column > narrow;
        const Frect bar_place = scale_look.GetWndRect(), words = number_look.GetWndRect();
        const float parted = both ? right - words.width() : left;
        number.SetWndRect(Frect().set(parted, words.lt.y, right, words.rb.y));
        number.SetTextAlignment(both ? CGameFont::alRight : CGameFont::alCenter);
        scale.SetWndRect(Frect().set(left, bar_place.lt.y, parted - gap_narrow, bar_place.rb.y));
        scale.Show(both && scaled);
    }
};

class CUICompareRow final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    explicit CUICompareRow(const SCompareLooks& looks) : CUIWindow("compare_row"), m_looks(looks)
    {
        if (looks.row_skin)
            SetShapeSkin(std::make_unique<SUIShapeSkin>(*looks.row_skin));
        m_name = item_text_like(*looks.label, *this);
        UI().Focus().RegisterFocusable(this);
    }
    ~CUICompareRow() override { UI().Focus().UnregisterFocusable(this); }

    using inherited::Show;
    // `first`: where the first column begins.
    void Show(const ui::ComparedRow& row, float first, float column)
    {
        m_name->SetText(row.name.c_str());
        m_name->SetWidth(first - m_name->GetWndPos().x);
        while (m_cells.size() < row.cells.size())
        {
            auto* const bar = xr_new<CUIShape>();
            bar->SetAutoDelete(true);
            bar->style = m_looks.bar->style;
            AttachChild(bar);
            m_cells.push_back({bar, item_text_like(*m_looks.value, *this)});
        }

        const float gap = m_looks.Gap(column);
        m_counts = row.counts;
        for (size_t i = 0; i < m_cells.size(); ++i)
        {
            if (i >= row.cells.size())
            {
                m_cells[i].bar->Show(false);
                m_cells[i].value->Show(false);
                continue;
            }
            const ui::ComparedRow::Cell& cell = row.cells[i];
            SCell& shown = m_cells[i];
            const float left = first + column * float(i) + gap, right = first + column * float(i + 1) - gap;
            const bool known = cell.share >= 0.f;
            m_looks.Stand(*shown.bar, *m_looks.bar, *shown.value, *m_looks.value, left, right, column, known && row.counts);
            SUIShapeStyle& ticks = shown.bar->style.Edit();
            ticks.fraction = std::max(cell.share, 0.f);
            ticks.fill = cell.best ? m_looks.best : m_looks.bar->style->fill;
            shown.value->Show(true);
            shown.value->SetText(known ? cell.words.c_str() : "-");
            shown.value->SetTextColor(cell.best ? m_looks.best : (row.counts ? m_looks.value : m_looks.label_quiet)->GetTextColor());
        }
        Light();
    }

    void OnFocusReceive() override
    {
        inherited::OnFocusReceive();
        Light();
    }
    void OnFocusLost() override
    {
        inherited::OnFocusLost();
        Light();
    }

    pcstr GetDebugType() override { return "CUICompareRow"; }

protected:
    u8 ShapeLook() const override { return CursorOverWindow() ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal; }

private:
    struct SCell
    {
        CUIShape* bar;
        CUIStatic* value;
    };

    void Light()
    {
        m_name->SetTextColor((CursorOverWindow() ? m_looks.label_lit : (m_counts ? m_looks.label : m_looks.label_quiet))->GetTextColor());
    }

    const SCompareLooks& m_looks;
    CUIStatic* m_name;
    xr_vector<SCell> m_cells;
    bool m_counts{true};
};

CUIItemCompare::CUIItemCompare() : CUIDialogWnd("compare_window"), m_looks(std::make_unique<SCompareLooks>())
{
    m_bWorkInPause = true;
}

CUIItemCompare::~CUIItemCompare() = default;

bool CUIItemCompare::Init(CUIXml& menu_xml)
{
    // a menu made for the comparison as it once was has no board: its node is passed by
    const auto has_window = [](CUIXml& xml) -> bool { return xml.NavigateToNode("compare_window:board", 0); };
    if (has_window(menu_xml))
    {
        InitFrom(menu_xml);
        return true;
    }
    CUIXml own;
    if (!own.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu_compare.xml", false) || !has_window(own))
        return false;
    InitFrom(own);
    return true;
}

void CUIItemCompare::AddPiece(CUIXml& xml, const pcstr path, const size_t index, CUIWindow* const window)
{
    if (!window)
        return;
    const auto says = [&](const pcstr attribute, const char way) -> bool { return strchr(xml.ReadAttrib(path, index, attribute, ""), way); };
    m_pieces.push_back({window, window->GetWndRect(), says("grow", 'x'), says("grow", 'y'), says("move", 'x'), says("move", 'y')});
}

void CUIItemCompare::InitFrom(CUIXml& xml)
{
    CUIXmlInit::InitWindow(xml, compare_node, 0, this);
    m_seen_rows = u32(std::max(1, xml.ReadAttribInt(compare_node, 0, "rows", g_beside_look->rows)));
    m_width_most = xml.ReadAttribFlt(compare_node, 0, "width_most", UI_BASE_WIDTH);
    m_column_least = xml.ReadAttribFlt(compare_node, 0, "column_width", 0.f);
    m_label_least = xml.ReadAttribFlt(compare_node, 0, "label_width", 0.f);
    m_label_gap = xml.ReadAttribFlt(compare_node, 0, "label_gap", 0.f);
    SCompareLooks& looks = *m_looks;
    looks.gap = xml.ReadAttribFlt(compare_node, 0, "gap", 0.f);
    looks.gap_narrow = xml.ReadAttribFlt(compare_node, 0, "gap_narrow", looks.gap);
    looks.narrow = xml.ReadAttribFlt(compare_node, 0, "narrow", 0.f);
    looks.best = UIShape::ReadColor(xml, compare_node, "best", looks.best);

    string256 path;
    const auto node = [&path](const pcstr child) { return strconcat(path, compare_node, ":", child); };
    UIHelper::CreateStatic(xml, node("shade"), this, false);
    m_board = UIHelper::CreateNormalWindow(xml, node("board"), this);

    m_board_place = m_board->GetWndRect();

    const XML_NODE root = xml.GetLocalRoot(), board = xml.NavigateToNode(node("board"), 0);
    xml.SetLocalRoot(board);
    for (int i = 0, pieces = xml.GetNodesNum(board, "piece"); i < pieces; ++i)
        AddPiece(xml, "piece", size_t(i), UIHelper::CreateStatic(xml, "piece", i, m_board));
    xml.SetLocalRoot(root);
    if (xml.NavigateToNode(node("board:column_winner"), 0))
    {
        m_winner = UIHelper::CreateShape(xml, path, m_board);
        AddPiece(xml, path, 0, m_winner);
    }

    if (xml.NavigateToNode(node("board:tabs"), 0))
    {
        m_tabs = xr_new<CUITabControl>();
        m_tabs->SetAutoDelete(true);
        m_board->AttachChild(m_tabs);
        m_tabs->SetMessageTarget(this); // the board they lie on passes nothing up
        CUIXmlInit::InitTabControl(xml, path, 0, m_tabs);
    }
    m_list = UIHelper::CreateShapeScrollView(xml, node("board:list"), m_board);
    m_list_place = m_list->GetWndRect();
    AddPiece(xml, path, 0, m_list);

    looks.picture = UIHelper::CreateNormalWindow(xml, node("board:picture"), m_board);
    m_cell = xml.ReadAttribFlt(path, 0, "cell", 0.f);
    looks.name = UIHelper::CreateStatic(xml, node("board:name"), m_board);
    looks.name_narrow = UIHelper::CreateStatic(xml, node("board:name_narrow"), m_board, false);
    looks.score = UIHelper::CreateShape(xml, node("board:score"), m_board);
    looks.points = UIHelper::CreateStatic(xml, node("board:points"), m_board);
    CUIWindow* const row = UIHelper::CreateNormalWindow(xml, node("board:row"), m_board);
    looks.row_skin = UIShape::ReadSkin(xml, path, 0);
    looks.row = row->GetWndRect();
    looks.label = UIHelper::CreateStatic(xml, node("board:row:label"), row);
    looks.label_lit = UIHelper::CreateStatic(xml, node("board:row:label_lit"), row, false);
    looks.label_quiet = UIHelper::CreateStatic(xml, node("board:row:label_quiet"), row, false);
    looks.value = UIHelper::CreateStatic(xml, node("board:row:value"), row);
    looks.bar = UIHelper::CreateShape(xml, node("board:row:bar"), row);
    if (!looks.name_narrow)
        looks.name_narrow = looks.name;
    if (!looks.label_lit)
        looks.label_lit = looks.label;
    if (!looks.label_quiet)
        looks.label_quiet = looks.label;
    for (CUIWindow* const look : std::initializer_list<CUIWindow*>{looks.picture, looks.name, looks.name_narrow, looks.score, looks.points, row})
        look->Show(false);

    InitHintStrip(xml, node("board:hint_strip"));
    AddPiece(xml, path, 0, HintStrip());

    // each of them moves everything
    const ui::Comparison& model = ui::comparison();
    for (const ui::Part* const part : std::initializer_list<const ui::Part*>{&model.items, &model.rows, &model.purpose})
        m_binder.Watch(*part, [] {});
}

void CUIItemCompare::Open(const std::span<const u16> things)
{
    ui::Comparison& model = ui::comparison();
    model.open(things);
    if (m_tabs)
        m_tabs->SetActiveTab(purpose_tabs[size_t(model.purpose.Get())]);
    if (!IsShown())
        ShowDialog(false);
    m_binder.Forget();
    if (m_binder.Show(model))
        Arrange();
    m_list->ScrollToBegin();
}

void CUIItemCompare::Update()
{
    inherited::Update();
    ui::Comparison& model = ui::comparison();
    if (m_binder.Show(model))
        Arrange();
    // what was compared is gone: eaten, sold, taken away by a script
    if (model.items.Size() < 2)
        Close();
}

CUIItemCompare::SColumn& CUIItemCompare::ColumnAt(const size_t index)
{
    while (m_columns.size() <= index)
    {
        SColumn& made = m_columns.emplace_back();
        made.icon = xr_new<CUIItemIcon>("picture");
        made.icon->SetAutoDelete(true);
        m_board->AttachChild(made.icon);
        made.name = item_text_like(*m_looks->name, *m_board);
        made.name->SetTextComplexMode(true);
        made.score = xr_new<CUIShape>();
        made.score->SetAutoDelete(true);
        made.score->style = m_looks->score->style;
        m_board->AttachChild(made.score);
        made.points = item_text_like(*m_looks->points, *m_board);
    }
    return m_columns[index];
}

CUICompareRow& CUIItemCompare::RowAt(const size_t index)
{
    while (m_rows.size() <= index)
    {
        auto* const row = xr_new<CUICompareRow>(*m_looks);
        m_rows.push_back(row);
        m_list->AddWindow(row, true);
    }
    return *m_rows[index];
}

void CUIItemCompare::Arrange()
{
    const ui::Comparison& model = ui::comparison();
    const SCompareLooks& looks = *m_looks;
    const size_t count = model.items.Size();
    if (!count)
        return;

    // The names of the rows take what the longest of them needs; the window is wider when its columns would be too narrow.
    float label = m_label_least;
    for (const auto& row : model.rows.Rows())
    {
        float needs = looks.label->GetFont()->SizeOf_(row.value.name.c_str());
        UI().ClientToScreenScaledWidth(needs);
        label = std::max(label, needs + m_label_gap);
    }
    const float sides = m_board_place.width() - m_list_place.width();
    const float width = clampr(sides + label + m_column_least * float(count), m_board_place.width(), std::max(m_board_place.width(), m_width_most));
    const float column = (width - sides - label) / float(count);

    // It is as high as its rows.
    const float wider = width - m_board_place.width(), lower = float(m_seen_rows - std::min(u32(model.rows.Size()), m_seen_rows)) * looks.row.height();
    const Fvector2 at{m_board_place.lt.x - wider * 0.5f, m_board_place.lt.y + lower * 0.5f};
    m_board->SetWndRect(Frect().set(at.x, at.y, at.x + width, at.y + m_board_place.height() - lower));
    for (const SPiece& piece : m_pieces)
    {
        Frect place = piece.place;
        place.rb.x += piece.wide ? wider : 0.f;
        place.rb.y -= piece.high ? lower : 0.f;
        place.add(piece.right ? wider : 0.f, piece.low ? -lower : 0.f);
        if (piece.window->GetParent() == this)
            place.add(at.x, at.y);
        piece.window->SetWndRect(place);
    }
    m_list->ForceUpdate();

    const float first = m_list_place.lt.x + label, gap = looks.Gap(column);
    CGameFont* const font = (column > looks.narrow ? looks.name : looks.name_narrow)->GetFont();
    bool any_best = false;
    for (size_t i = 0; i < std::max(count, m_columns.size()); ++i)
    {
        const SColumn& shown = ColumnAt(i);
        const bool filled = i < count;
        shown.icon->Show(filled);
        shown.name->Show(filled);
        const bool scored = filled && model.items[i].score >= 0.f;
        shown.score->Show(scored);
        shown.points->Show(scored);
        if (!filled)
            continue;

        const ui::ComparedItem& item = model.items[i];
        const float left = first + column * float(i);
        const auto stand = [&](CUIWindow& window, const CUIWindow& as)
        {
            const Frect place = as.GetWndRect();
            window.SetWndRect(Frect().set(left + gap, place.lt.y, left + column - gap, place.rb.y));
        };
        stand(*shown.icon, *looks.picture);
        shown.icon->Show(item.item, false, m_cell);
        stand(*shown.name, *looks.name);
        shown.name->SetFont(font);
        shown.name->SetText(item.item.name.c_str());
        looks.Stand(*shown.score, *looks.score, *shown.points, *looks.points, left + gap, left + column - gap, column, scored);
        SUIShapeStyle& ticks = shown.score->style.Edit();
        ticks.fraction = std::max(item.score, 0.f);
        ticks.fill = item.best ? looks.best : looks.score->style->fill;
        shown.points->SetText(ui::decimal(item.score * 100.f, 0).c_str());
        shown.points->SetTextColor(item.best ? looks.best : looks.points->GetTextColor());

        if (item.best && m_winner)
        {
            any_best = true;
            const Frect place = m_winner->GetWndRect();
            m_winner->SetWndRect(Frect().set(left, place.lt.y, left + column, place.rb.y));
        }
    }
    if (m_winner)
        m_winner->Show(any_best);

    const size_t rows = model.rows.Size();
    while (m_rows.size() > rows)
    {
        m_list->RemoveWindow(m_rows.back());
        m_rows.pop_back();
    }
    for (size_t i = 0; i < rows; ++i)
    {
        CUICompareRow& row = RowAt(i);
        row.SetWndSize({looks.row.width() + wider, looks.row.height()});
        row.Show(model.rows[i], label - looks.row.lt.x, column);
    }
}

CUIWindow* CUIItemCompare::PadEntry() { return m_rows.empty() ? nullptr : m_rows.front(); }

bool CUIItemCompare::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_DOWN || mouse_action == WINDOW_RBUTTON_DOWN)
    {
        // a click beside the window closes it
        Frect board;
        m_board->GetAbsoluteRect(board);
        Fvector2 at = GetUICursor().GetCursorPosition();
        if (!board.in(at))
        {
            Close();
            return true;
        }
    }
    inherited::OnMouseAction(x, y, mouse_action);
    return true;
}

bool CUIItemCompare::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    const bool inventory = !CPadStage::IsButton(dik) && IsBinded(kINVENTORY, dik);
    if (keyboard_action != WINDOW_KEY_PRESSED ||
        !(inventory || IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
        return false;
    Close();
    return true;
}

void CUIItemCompare::SendMessage(CUIWindow* const window, const s16 msg, void* const data)
{
    if (msg != TAB_CHANGED || window != m_tabs)
        return inherited::SendMessage(window, msg, data);
    const bool sale = m_tabs->GetActiveId() == purpose_tabs[size_t(ui::ComparePurpose::Sale)];
    ui::comparison().choose(sale ? ui::ComparePurpose::Sale : ui::ComparePurpose::Use);
}

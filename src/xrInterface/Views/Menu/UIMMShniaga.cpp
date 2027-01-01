#include "pch.hpp"
#include "xrInterface/Views/Menu/UIMMShniaga.h"

#include "Common/object_broker.h"
#include "xrCore/Tuning.h"
#include "xrInterface/Model/Menu.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Menu/MMSound.h"
#include "xrServices/ModOptOut.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"

#include <cmath>

namespace
{
// configs\engine\menu_lines.ltx
struct MenuLines
{
    xr_vector<xr_string> start_game;
    u32 first_repeat, next_repeat;
    u32 mark_behind, slide_least;
    float slide, slide_curve;

    void Read(const Tuning::Section& in)
    {
        in(start_game, "start_game");
        in(first_repeat, "first_repeat");
        in(next_repeat, "next_repeat");
        in(mark_behind, "mark_behind", 0, 255);
        in(slide_least, "slide_least", 1);
        in(slide, "slide", 0.f);
        in(slide_curve, "slide_curve", EPS);
    }
};
const Tuning::Table<MenuLines> g_menu_lines{"engine_menu_lines"};

bool line_can(std::string_view name)
{
    const ui::Menu& menu = ui::menu();
    if (menu.blocked && std::ranges::find(g_menu_lines->start_game, name) != g_menu_lines->start_game.end())
        return false;
    return name == "btn_load" ? bool(menu.saves) : name == "btn_lastsave" ? bool(menu.last) : true;
}
} // namespace

CUIMenuLine::CUIMenuLine() : CUIStatic(CUIMenuLine::GetDebugType()) { UI().Focus().RegisterFocusable(this); }
CUIMenuLine::~CUIMenuLine() { UI().Focus().UnregisterFocusable(this); }

CUIMMShniaga::CUIMMShniaga() : CUIWindow(CUIMMShniaga::GetDebugType()), m_sound(std::make_unique<CMMSound>())
{
    m_view = xr_new<CUIScrollView>();
    m_view->SetAutoDelete(true);
    AttachChild(m_view);
    m_shniaga = xr_new<CUIStatic>("Shniaga");
    m_shniaga->SetAutoDelete(true);
    AttachChild(m_shniaga);
    // What the mark does to the picture under it, in the layouts that have it.
    m_magnifier = xr_new<CUIStatic>("Magnifier");
    m_magnifier->SetAutoDelete(true);
    m_shniaga->AttachChild(m_magnifier);
    m_magnifier->SetPPMode();

    const ui::Menu& menu = ui::menu();
    for (const ui::Part* part : std::initializer_list<const ui::Part*>{&menu.saves, &menu.last, &menu.blocked})
        m_shown.Watch(*part, [this] { DimLines(); });
    StayAwake(true);
}

CUIMMShniaga::~CUIMMShniaga()
{
    for (Page& page : m_pages)
        DropPage(page);
}

void CUIMMShniaga::InitShniaga(CUIXml& xml_doc, pcstr path)
{
    string256 node;
    CUIXmlInit::InitWindow(xml_doc, path, 0, this);
    CUIXmlInit::InitStatic(xml_doc, strconcat(node, path, ":shniaga:magnifire"), 0, m_magnifier);
    m_mag_pos = m_magnifier->GetWndPos().x;
    CUIXmlInit::InitStatic(xml_doc, strconcat(node, path, ":shniaga"), 0, m_shniaga);
    m_anims[0] = UIHelper::CreateStatic(xml_doc, strconcat(node, path, ":shniaga:left_anim"), m_shniaga, false);
    m_anims[1] = UIHelper::CreateStatic(xml_doc, strconcat(node, path, ":shniaga:right_anim"), m_shniaga, false);
    UIHelper::CreateStatic(xml_doc, strconcat(node, path, ":shniaga:left_grating"), m_shniaga, false);
    UIHelper::CreateStatic(xml_doc, strconcat(node, path, ":shniaga:right_grating"), m_shniaga, false);

    CUIXmlInit::InitScrollView(xml_doc, strconcat(node, path, ":buttons_region"), 0, m_view);
    m_view_top = m_view->GetWndPos().y;
    m_offset = xml_doc.ReadFlt(strconcat(node, path, ":shniaga:magnifire:y_offset"), 0, 0);

    ui::Menu& menu = ui::menu();
    menu.Refresh();
    const pcstr page = menu.page();
    const std::string_view first = page ? page : "menu_main";
    ReadPage(m_pages[epi_main], xml_doc, first.data());
    if (!first.starts_with("menu_main_single"))
        ReadPage(m_pages[epi_new_game], xml_doc, "menu_new_game");
    ReadPage(m_pages[epi_new_network_game], xml_doc, "menu_network_game", false);

    m_sound->Init(xml_doc, "menu_sound");
    ShowPage(epi_main);
}

void CUIMMShniaga::ReadPage(Page& page, CUIXml& xml_doc, pcstr path, bool required)
{
    float height = xml_doc.ReadAttribFlt("button", 0, "h");
    if (fis_zero(height))
        height = xml_doc.ReadAttribFlt(path, 0, "btn_height");
    R_ASSERT(height > 0 || !required);

    u32 usual;
    CGameFont* font;
    CUIXmlInit::InitFont(xml_doc, path, 0, usual, font);
    if (!font)
    {
        R_ASSERT(!required);
        return;
    }
    const u32 chosen = UIShape::ReadColor(xml_doc, path, "chosen_color", usual);
    const u32 dim = UIShape::ReadColor(xml_doc, path, "dim_color", UIShape::ParseColor("$text_muted", usual));
    page.centered = xml_doc.ReadAttribInt(path, 0, "centered", 0) != 0;

    const auto add = [&](pcstr name, pcstr caption) {
        auto* line = xr_new<CUIMenuLine>();
        line->SetWndSize({m_view->GetDesiredChildWidth(), height});
        line->SetFont(font);
        line->SetTextComplexMode(false);
        line->SetTextST(caption);
        line->SetTextAlignment(CGameFont::alCenter);
        line->SetVTextAlignment(valCenter);
        line->SetColors(usual, chosen, dim);
        line->SetWindowName(name);
        line->SetMessageTarget(this);
        page.lines.push_back(line);
    };

    // The report goes to this project's tracker; once a mod changed the build, reports from it describe another game, so
    // the entry disappears with the updates.
    const std::string_view page_name(path);
    bool report = page_name.starts_with("menu_main") && !ModOptOut::AutoUpdateDisabled();
    // The entry of the mods is added here rather than in ui_mm_main.xml: a mod that replaces the layout or the script of the
    // menu would otherwise take it away. Only the pages shown without a level: an update is never staged under a running
    // game.
    bool mods = page_name == "menu_main" || page_name == "menu_main_last_save" || page_name == "menu_main_logout";

    // Of the pause alone, and added here for the same reason.
    const bool pause = page_name == "menu_main_single";
    bool quick_save = pause, photo = pause;

    const int count = xml_doc.GetNodesNum(path, 0, "btn");
    xml_doc.SetLocalRoot(xml_doc.NavigateToNode(path, 0));
    for (int i = 0; i < count; ++i)
    {
        const pcstr name = xml_doc.ReadAttrib("btn", i, "name");
        if (!xr_strcmp(name, "btn_quit_to_mm") || !xr_strcmp(name, "btn_quit"))
        {
            if (std::exchange(quick_save, false))
                add("btn_quick_save", "ui_mm_quick_save");
            if (std::exchange(photo, false))
                add("btn_photo_mode", "ui_mm_photo_mode");
            if (std::exchange(mods, false))
                add("btn_mods", "ui_mm_mods");
            if (std::exchange(report, false))
                add("btn_bug_report", "ui_mm_bug_report");
        }
        add(name, xml_doc.ReadAttrib("btn", i, "caption"));
        if (!xr_strcmp(name, "btn_ret") && std::exchange(quick_save, false))
            add("btn_quick_save", "ui_mm_quick_save");
        if (!xr_strcmp(name, "btn_save") && std::exchange(photo, false))
            add("btn_photo_mode", "ui_mm_photo_mode");
    }
    if (mods)
        add("btn_mods", "ui_mm_mods");
    xml_doc.SetLocalRoot(xml_doc.GetRoot());
    DimLines();
}

void CUIMMShniaga::DropPage(Page& page)
{
    if (std::ranges::find(page.lines, m_selected) != page.lines.end())
    {
        m_selected = nullptr;
        m_view->Clear();
    }
    delete_data(page.lines);
}

void CUIMMShniaga::SetPage(enum_page_id page_id, pcstr xml_file, pcstr xml_path)
{
    if (page_id < epi_main || page_id >= epi_none)
        return;
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_file);
    DropPage(m_pages[page_id]);
    ReadPage(m_pages[page_id], xml, xml_path);
    if (m_page == page_id)
        ShowPage(page_id);
}

void CUIMMShniaga::ShowPage(enum_page_id page_id)
{
    if (page_id < epi_main || page_id >= epi_none || m_pages[page_id].lines.empty())
        return;
    if (m_selected && m_page != page_id)
        m_pages[m_page].left_at = m_selected->WindowName();
    m_page = page_id;

    const Page& page = m_pages[page_id];
    m_view->Clear();
    float height = 0.f;
    for (CUIMenuLine* line : page.lines)
    {
        m_view->AddWindow(line, false);
        height += line->GetHeight();
    }
    m_view->SetWndPos({m_view->GetWndPos().x, page.centered ? _max((GetHeight() - height) / 2.f, 0.f) : m_view_top});

    // The player comes back to where he left the page, and to the difficulty of his last game.
    CUIMenuLine* line = Line(page.left_at.c_str());
    if (page_id == epi_new_game && !line)
        line = Line(ui::menu().difficulty());
    Select(line && line->IsEnabled() ? line : NextLine(nullptr, 1, true), false);
}

void CUIMMShniaga::EnableLine(pcstr name, bool enabled)
{
    for (Page& page : m_pages)
    {
        for (CUIMenuLine* line : page.lines)
        {
            // Where the script forbids to save, it forbids the quick save as well.
            const bool of_save = !xr_strcmp(name, "btn_save") && !xr_strcmp(line->WindowName(), "btn_quick_save");
            if (of_save || !xr_strcmp(line->WindowName(), name))
                line->held = !enabled;
        }
    }
    DimLines();
}

void CUIMMShniaga::DimLines()
{
    for (Page& page : m_pages)
    {
        for (CUIMenuLine* line : page.lines)
        {
            line->Enable(!line->held && line_can(line->WindowName().c_str()));
            line->ShowChosen(line == m_selected);
        }
    }
    if (m_selected && !m_selected->IsEnabled())
        Select(NextLine(m_selected, 1, true));
}

CUIMenuLine* CUIMMShniaga::Line(pcstr name)
{
    if (!name || m_page == epi_none)
        return nullptr;
    const auto& lines = m_pages[m_page].lines;
    const auto it = std::ranges::find_if(lines, [name](const CUIMenuLine* line) { return !xr_strcmp(line->WindowName(), name); });
    return it != lines.end() ? *it : nullptr;
}

CUIMenuLine* CUIMMShniaga::LineAt(const Fvector2& cursor)
{
    Frect area;
    m_view->GetAbsoluteRect(area);
    if (m_page == epi_none || !area.in(cursor.x, cursor.y))
        return nullptr;
    for (CUIMenuLine* line : m_pages[m_page].lines)
    {
        line->GetAbsoluteRect(area);
        if (area.in(cursor.x, cursor.y))
            return line;
    }
    return nullptr;
}

// The next line with something to do; none when there is no such one that way.
CUIMenuLine* CUIMMShniaga::NextLine(CUIMenuLine* from, int way, bool round)
{
    const auto& lines = m_pages[m_page].lines;
    const int count = int(lines.size());
    const auto it = std::ranges::find(lines, from);
    int at = it != lines.end() ? int(it - lines.begin()) : way > 0 ? -1 : count;
    for (int i = 0; i < count; ++i)
    {
        at += way;
        if (at < 0 || at >= count)
        {
            if (!round)
                return nullptr;
            at = way > 0 ? 0 : count - 1;
        }
        if (lines[at]->IsEnabled())
            return lines[at];
    }
    return nullptr;
}

bool CUIMMShniaga::FocusIsElsewhere() const
{
    CUIWindow* focused = UI().Focus().GetFocused();
    return focused && UI().Focus().IsValuable(focused) && !focused->GetWindowBeforeParent(this);
}

void CUIMMShniaga::Select(CUIMenuLine* line, bool slide)
{
    if (line != m_selected)
    {
        if (m_selected)
            m_selected->ShowChosen(false);
        m_selected = line;
        if (line)
            line->ShowChosen(true);
    }
    if (!line)
        return;
    m_view->Reveal(*line);

    if (m_sliding)
        m_sound->whell_Stop();
    m_sliding = slide;
    if (!slide)
    {
        PlaceMark(MarkPlace());
        return;
    }
    m_sound->whell_Play();
    m_sound->whell_Click();
    m_start_time = Device.dwTimeContinual;
    m_origin = m_shniaga->GetWndPos().y;
    m_run_time = _max(g_menu_lines->slide_least,
        u32(std::log(1.f + _abs(MarkPlace() - m_origin)) / std::log(GetHeight()) * g_menu_lines->slide));
}

// Down from the last line the gamepad and the arrows come to what lies under the lines, the links of the corner.
bool CUIMMShniaga::Step(int way)
{
    auto& focus = UI().Focus();
    CUIMenuLine* line = NextLine(m_selected, way, false);
    if (!line && way > 0 && m_selected)
    {
        const auto [ahead, aside] = focus.FindClosestFocusable(m_selected->GetAbsoluteCenterPos(), FocusDirection::Down);
        for (CUIWindow* to : {ahead, aside})
        {
            if (to && !to->GetWindowBeforeParent(this))
            {
                focus.SetFocused(to);
                return true;
            }
        }
    }
    if (!line)
        line = NextLine(m_selected, way, true);
    if (line && line != m_selected)
        Select(line);
    if (line && UIPadGlyph::InUse())
        focus.SetFocused(line);
    return true;
}

void CUIMMShniaga::Act()
{
    if (!m_selected || !m_selected->IsEnabled())
        return;
    const std::string_view name = m_selected->WindowName().c_str();
    const bool other_page = name == "btn_new_game" ? !m_pages[epi_new_game].lines.empty() : name == "btn_new_back";
    if (other_page)
    {
        ShowPage(name == "btn_new_game" ? epi_new_game : epi_main);
        if (UIPadGlyph::InUse())
            UI().Focus().SetFocused(m_selected);
    }
    else if (name == "btn_bug_report")
        ui::menu().report();
    else if (name == "btn_mods")
        ui::menu().mods();
    else if (const bool photo = name == "btn_photo_mode"; photo || name == "btn_quick_save")
    {
        // The way back to the game is the script's: it has work of its own to do there.
        if (CUIMenuLine* back = Line("btn_ret"))
            GetMessageTarget()->SendMessage(back, BUTTON_CLICKED);
        photo ? ui::menu().photo() : ui::menu().quick_save();
    }
    else
        GetMessageTarget()->SendMessage(m_selected, BUTTON_CLICKED);
}

void CUIMMShniaga::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    CUIWindow::SendMessage(pWnd, msg, pData);
    if (msg != WINDOW_FOCUS_RECEIVED || m_page == epi_none)
        return;
    const auto& lines = m_pages[m_page].lines;
    const auto it = std::ranges::find(lines, pWnd);
    if (it != lines.end() && *it != m_selected && (*it)->IsEnabled())
        Select(*it);
}

bool CUIMMShniaga::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_DOWN)
    {
        const Fvector2 cursor = UI().GetUICursor().GetCursorPosition();
        CUIMenuLine* line = LineAt(cursor);
        Frect mark;
        m_magnifier->GetAbsoluteRect(mark);
        // Of a line that has nothing to do the script says why.
        if (line && line->held)
        {
            CUIMenuLine* const save = !xr_strcmp(line->WindowName(), "btn_quick_save") ? Line("btn_save") : nullptr;
            GetMessageTarget()->SendMessage(save ? save : line, BUTTON_CLICKED);
            return true;
        }
        if (line ? line->IsEnabled() : mark.in(cursor.x, cursor.y))
        {
            if (line && line != m_selected)
                Select(line);
            Act();
            return true;
        }
    }
    return CUIWindow::OnMouseAction(x, y, mouse_action);
}

bool CUIMMShniaga::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (CUIWindow::OnKeyboardAction(dik, keyboard_action))
        return true;
    if ((keyboard_action != WINDOW_KEY_PRESSED && keyboard_action != WINDOW_KEY_HOLD) || FocusIsElsewhere())
        return false;

    const bool pad = CPadStage::IsButton(dik);
    const bool pressed = keyboard_action == WINDOW_KEY_PRESSED;
    const EGameActions action = IsBinded(kQUIT, dik) ? kUI_BACK : GetBindedAction(dik, EKeyContext::UI);
    switch (action)
    {
    case kUI_ACCEPT:
        // The gamepad presses what its cursor stands over.
        if (!pressed || (pad && !LineAt(UI().GetUICursor().GetCursorPosition())))
            return false;
        Act();
        return true;

    case kUI_BACK:
        if (!pressed || m_page == epi_main)
            return false;
        ShowPage(epi_main);
        if (UIPadGlyph::InUse())
            UI().Focus().SetFocused(m_selected);
        return true;

    // The steps of the gamepad come as those of its stick (CPadStage).
    case kUI_MOVE_UP:
    case kUI_MOVE_DOWN:
        if (pad)
            return false;
        if (!pressed && Device.dwTimeContinual < m_repeat_at)
            return true;
        m_repeat_at = Device.dwTimeContinual + (pressed ? g_menu_lines->first_repeat : g_menu_lines->next_repeat);
        return Step(action == kUI_MOVE_UP ? -1 : 1);

    default: return false;
    }
}

bool CUIMMShniaga::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (controller_action == WINDOW_KEY_PRESSED && IsBinded(kUI_MOVE, axis, EKeyContext::UI) && !fis_zero(state.y) &&
        !FocusIsElsewhere())
        return Step(state.y < 0.f ? -1 : 1);
    return CUIWindow::OnControllerAction(axis, state, controller_action);
}

// What the lines stand on gives way to a module's screen, whatever a global mod named its textures. The menu's script
// attaches this window after making it, so its parent is known only later.
void CUIMMShniaga::MarkBackdrop()
{
    m_backdrop_marked = true;
    const std::function<void(CUIWindow*)> mark = [&mark](CUIWindow* w) {
        if (auto* st = smart_cast<CUIStatic*>(w))
            st->MarkBackdrop();
        for (CUIWindow* child : w->GetChildWndList())
            mark(child);
    };
    for (CUIWindow* w : GetParent()->GetChildWndList())
    {
        if (w == this)
            break;
        if (w->GetWndRect().width() >= UI_BASE_WIDTH - 1.f && w->GetWndRect().height() >= UI_BASE_HEIGHT - 1.f)
            mark(w);
    }
}

// Where the mark comes to rest: at the line chosen, wherever the scrolling has it.
float CUIMMShniaga::MarkPlace() const
{
    if (!m_selected)
        return m_shniaga->GetWndPos().y;
    Fvector2 line, view;
    m_selected->GetAbsolutePos(line);
    m_view->GetAbsolutePos(view);
    return line.y - view.y + m_view->GetWndPos().y - m_view_top - m_magnifier->GetWndPos().y + m_offset;
}

void CUIMMShniaga::PlaceMark(float y)
{
    if (fsimilar(m_shniaga->GetWndPos().y, y))
        return;
    m_shniaga->SetWndPos({m_shniaga->GetWndPos().x, y});
    if (!m_anims[0])
        return;
    const float round = PI * m_anims[0]->GetHeight();
    const float turn = PI_MUL_2 * (y / round - std::floor(y / round));
    m_anims[0]->SetHeading(-turn);
    if (m_anims[1])
        m_anims[1]->SetHeading(turn);
}

void CUIMMShniaga::Update()
{
    if (!m_backdrop_marked && GetParent())
        MarkBackdrop();
    m_shown.Show(ui::menu());

    if (m_sliding)
    {
        const u32 passed = Device.dwTimeContinual - m_start_time;
        m_sliding = passed < m_run_time;
        if (!m_sliding)
            m_sound->whell_Stop();
        const float curve = g_menu_lines->slide_curve;
        const float way = m_sliding ? std::log(1.f + passed * curve / m_run_time) / std::log(1.f + curve) : 1.f;
        PlaceMark(m_origin + (MarkPlace() - m_origin) * way);
    }
    else
        PlaceMark(MarkPlace());

    m_shniaga->SetVisible(m_selected && !FocusIsElsewhere());
    auto* dialog = smart_cast<CUIDialogWnd*>(GetTop());
    const bool behind = dialog && dialog->GetHolder() && dialog->GetHolder()->TopInputReceiver() != dialog;
    if (std::exchange(m_behind, behind) != behind)
        m_shniaga->SetMotion({}, behind ? color_rgba(255, 255, 255, g_menu_lines->mark_behind) : 0xFFFFFFFF);

    CUIWindow::Update();
}

bool b_shniaganeed_pp = true;
void CUIMMShniaga::SetVisibleMagnifier(bool f)
{
    b_shniaganeed_pp = f;
    m_magnifier->SetWndPos({f ? m_mag_pos : UI_BASE_WIDTH + 1.f, m_magnifier->GetWndPos().y});
}

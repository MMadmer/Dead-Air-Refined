// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Photo/UIPhotoWnd.h"

#include "xrInterface/Stage/Narrator.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr pcstr layout = "ui_photo.xml";
constexpr u32 first_repeat = 350, next_repeat = 60; // ms
constexpr u32 notice_length = 2500;
constexpr u32 shutter_length = 90;
constexpr float screen_shape = float(UI_BASE_WIDTH) / float(UI_BASE_HEIGHT);

// A key the player flies by is not a key of the panel.
bool flies(int key)
{
    return std::ranges::any_of(std::array{kFWD, kBACK, kL_STRAFE, kR_STRAFE, kJUMP, kCROUCH, kL_LOOKOUT, kR_LOOKOUT, kACCEL, kSPRINT_TOGGLE},
        [key](EGameActions action) { return IsBinded(action, key); });
}

bool repeats(int key)
{
    switch (key)
    {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT:
    case XR_CONTROLLER_BUTTON_DPAD_UP:
    case XR_CONTROLLER_BUTTON_DPAD_DOWN:
    case XR_CONTROLLER_BUTTON_DPAD_LEFT:
    case XR_CONTROLLER_BUTTON_DPAD_RIGHT: return true;
    default: return false;
    }
}
} // namespace

// Over the picture and under the panel. It has no parts, so that the player's scale of the interface leaves it on its places.
class CUIPhotoFrame final : public CUIWindow
{
public:
    explicit CUIPhotoFrame(const CUIXml& xml) : CUIWindow("photo_frame")
    {
        UIShape::Read(xml, "frame:bar", 0, m_bar);
        UIShape::Read(xml, "frame:line", 0, m_line);
        UIShape::Read(xml, "frame:mark", 0, m_mark);
        m_line_width = xml.ReadAttribFlt("frame:line", 0, "height", 1.f);
        m_mark_size = xml.ReadAttribFlt("frame:mark", 0, "height", 30.f);
    }

    UIShown<float> aspect{this}; // 0: the picture is the screen
    UIShown<ui::PhotoGuides> guides{this};
    UIShown<ui::PhotoPoint> mark{this};
    UIShown<bool> marked{this}, helps{this}, shut{this};

    void Draw() override
    {
        if (shut)
            return UIShape::Draw(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT), m_bar);
        const Frect picture = Picture();
        // The cut edges lie at two sides, or at none.
        for (const Frect& edge : {Frect().set(0.f, 0.f, UI_BASE_WIDTH, picture.lt.y), Frect().set(0.f, picture.rb.y, UI_BASE_WIDTH, UI_BASE_HEIGHT),
                 Frect().set(0.f, 0.f, picture.lt.x, UI_BASE_HEIGHT), Frect().set(picture.rb.x, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT)})
        {
            if (edge.width() > 0.1f && edge.height() > 0.1f)
                UIShape::Draw(edge, m_bar);
        }
        if (!helps)
            return;
        switch (guides)
        {
        case ui::PhotoGuides::Thirds: Lines(picture, {1.f / 3.f, 2.f / 3.f}); break;
        case ui::PhotoGuides::Golden: Lines(picture, {0.382f, 0.618f}); break;
        case ui::PhotoGuides::Centre: Lines(picture, {0.5f}); break;
        case ui::PhotoGuides::None: break;
        }
        if (marked)
        {
            const Fvector2 half{m_mark_size * 0.5f * UI().get_current_kx(), m_mark_size * 0.5f};
            const Fvector2 at{mark->x * UI_BASE_WIDTH, mark->y * UI_BASE_HEIGHT};
            UIShape::Draw(Frect().set(at.x - half.x, at.y - half.y, at.x + half.x, at.y + half.y), m_mark);
        }
    }
    pcstr GetDebugType() override { return "CUIPhotoFrame"; }

private:
    [[nodiscard]] Frect Picture() const
    {
        const float screen = screen_shape / UI().get_current_kx();
        const float wide = aspect > 0.f ? std::min(aspect / screen, 1.f) : 1.f, high = aspect > 0.f ? std::min(screen / aspect, 1.f) : 1.f;
        const Fvector2 edge{UI_BASE_WIDTH * (1.f - wide) * 0.5f, UI_BASE_HEIGHT * (1.f - high) * 0.5f};
        return Frect().set(edge.x, edge.y, UI_BASE_WIDTH - edge.x, UI_BASE_HEIGHT - edge.y);
    }

    void Lines(const Frect& in, std::initializer_list<float> shares) const
    {
        const Fvector2 half{m_line_width * 0.5f * UI().get_current_kx(), m_line_width * 0.5f};
        for (const float share : shares)
        {
            const float x = in.lt.x + in.width() * share, y = in.lt.y + in.height() * share;
            UIShape::Draw(Frect().set(x - half.x, in.lt.y, x + half.x, in.rb.y), m_line);
            UIShape::Draw(Frect().set(in.lt.x, y - half.y, in.rb.x, y + half.y), m_line);
        }
    }

    SUIShapeStyle m_bar, m_line, m_mark;
    float m_line_width, m_mark_size;
};

// A row of the panel: its name, its value, and the scale or the arrows of a choice.
class CUIPhotoRow final : public CUIWindow
{
public:
    CUIPhotoRow(CUIPhotoWnd& owner, CUIXml& xml, size_t place) : CUIWindow("photo_row"), m_owner(owner), m_place(place)
    {
        constexpr pcstr path = "main:rows:row";
        CUIXmlInit::InitWindow(xml, path, 0, this);
        const auto at = [&xml, this](pcstr name)
        {
            string128 node;
            return UIHelper::CreateNormalWindow(xml, strconcat(node, path, ":", name), this);
        };
        m_name = UIHelper::CreateStatic(xml, "main:rows:row:name", this);
        m_words = UIHelper::CreateStatic(xml, "main:rows:row:words", this);
        m_choice = UIHelper::CreateStatic(xml, "main:rows:row:choice", this);
        m_name->SetEllipsis(true);
        m_choice->SetEllipsis(true);
        m_scale = at("scale");
        m_less = at("less");
        m_more = at("more");
    }

    void Take(const ui::PhotoRow* row, bool chosen)
    {
        Show(row);
        if (!row)
            return;
        m_chosen = chosen;
        if (m_row == *row)
            return;
        m_row = *row;
        using Kind = ui::PhotoRow::Kind;
        const bool scale = m_row.kind == Kind::Scale, choice = m_row.kind == Kind::Choice || m_row.kind == Kind::Switch;
        m_name->SetText(m_row.caption.c_str());
        m_words->SetText(m_row.words.c_str());
        m_choice->SetText(m_row.words.c_str());
        m_words->Show(scale);
        m_choice->Show(choice);
        m_less->Show(choice);
        m_more->Show(choice);
        m_scale->Show(scale);
        if (SUIShapeSkin* const skin = m_scale->GetShapeSkin(); skin && std::exchange(skin->looks[SUIShapeSkin::Normal].fraction, m_row.share) != m_row.share)
            m_scale->Stale();
    }

    bool OnMouseAction(float x, float y, EUIMessages action) override
    {
        if (m_dragged)
        {
            if (action == WINDOW_MOUSE_MOVE)
                Drag(x);
            else if (action == WINDOW_LBUTTON_UP)
            {
                m_dragged = false;
                GetParent()->SetCapture(this, false);
            }
            return true;
        }
        switch (action)
        {
        case WINDOW_LBUTTON_DOWN:
        case WINDOW_LBUTTON_DB_CLICK: Take(x); return true;
        case WINDOW_MOUSE_WHEEL_UP:
        case WINDOW_MOUSE_WHEEL_DOWN:
            m_owner.Choose(m_place);
            ui::photo().step(m_row.id, action == WINDOW_MOUSE_WHEEL_UP ? 1 : -1);
            return true;
        default: return CUIWindow::OnMouseAction(x, y, action);
        }
    }
    pcstr GetDebugType() override { return "CUIPhotoRow"; }

protected:
    u8 ShapeLook() const override
    {
        return m_chosen ? SUIShapeSkin::Checked : CursorOverWindow() ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal;
    }

private:
    void Take(float x)
    {
        m_owner.Choose(m_place);
        switch (m_row.kind)
        {
        case ui::PhotoRow::Kind::Scale:
            m_dragged = true;
            GetParent()->SetCapture(this, true);
            Drag(x);
            break;
        case ui::PhotoRow::Kind::Act: ui::photo().act(m_row.id); break;
        default: ui::photo().step(m_row.id, x >= m_less->GetWndPos().x && x < m_choice->GetWndPos().x ? -1 : 1);
        }
    }

    void Drag(float x) { ui::photo().set(m_row.id, std::clamp((x - m_scale->GetWndPos().x) / std::max(m_scale->GetWidth(), 1.f), 0.f, 1.f)); }

    CUIPhotoWnd& m_owner;
    size_t m_place;
    ui::PhotoRow m_row{.id = u32(-1)};
    UIShown<bool> m_chosen{this};
    bool m_dragged{};
    CUIStatic *m_name, *m_words, *m_choice;
    CUIWindow *m_scale, *m_less, *m_more;
};

CUIPhotoWnd::CUIPhotoWnd() : CUIDialogWnd("CUIPhotoWnd") { m_bWorkInPause = true; }
CUIPhotoWnd::~CUIPhotoWnd() = default;

bool CUIPhotoWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, layout, false) || !xml.NavigateToNode("main:rows:row", 0))
    {
        Msg("! [photo mode] %s is missing or is of an older game: the mode stays closed", layout);
        return false;
    }
    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
    const auto taken = [](CUIWindow& parent, auto* part)
    {
        part->SetAutoDelete(true);
        parent.AttachChild(part);
        return part;
    };
    m_frame = taken(*this, xr_new<CUIPhotoFrame>(xml));
    m_frame->SetWndRect(GetWndRect());
    m_panel = UIHelper::CreateNormalWindow(xml, "main", this);
    m_page_name = UIHelper::CreateStatic(xml, "main:caption", m_panel);
    m_back = UIHelper::CreateNormalWindow(xml, "main:back", m_panel);
    m_on = UIHelper::CreateNormalWindow(xml, "main:on", m_panel);
    m_clock = UIHelper::CreateNormalWindow(xml, "main:clock", m_panel);
    m_pace = UIHelper::CreateStatic(xml, "main:pace", m_panel);
    m_notice = UIHelper::CreateStatic(xml, "main:notice", m_panel);
    m_notice->Show(false);
    MakePages(xml);

    CUIWindow* const rows = UIHelper::CreateNormalWindow(xml, "main:rows", m_panel);
    const float height = xml.ReadAttribFlt("main:rows", 0, "row_height", 40.f);
    for (size_t i = 0; i < std::max<size_t>(size_t(rows->GetHeight() / height + 0.01f), 1); ++i)
    {
        auto* const row = taken(*rows, xr_new<CUIPhotoRow>(*this, xml, i));
        row->SetWndPos({row->GetWndPos().x, float(i) * height});
        m_rows.push_back(row);
    }
    InitHintStrip(xml, "main:hint_strip", m_panel);

    ui::Photo& model = ui::photo();
    m_shots = model.shots.Get();
    m_shown.Bind(model.page, [this](u32) { ShowPage(); });
    m_shown.Watch(model.rows, [this] { ShowRows(); });
    m_shown.Bind(model.panel, [this](bool) { ShowPanel(); });
    m_shown.Bind(model.pace, [this](const xr_string& words) { m_pace->SetText(words.c_str()); });
    m_shown.Bind(model.aspect, [this](float aspect) { m_frame->aspect = aspect; });
    m_shown.Bind(model.guides, [this](ui::PhotoGuides guides) { m_frame->guides = guides; });
    m_shown.Bind(model.focused, [this](bool focused) { m_frame->marked = focused; });
    m_shown.Bind(model.focus_at, [this](const ui::PhotoPoint& at) { m_frame->mark = at; });
    m_shown.Bind(model.shots, [this](u32 shots)
    {
        if (std::exchange(m_shots, shots) != shots)
            m_notice_till = Device.dwTimeContinual + notice_length;
    });
    return true;
}

void CUIPhotoWnd::MakePages(const CUIXml& xml)
{
    const size_t count = ui::photo().pages ? ui::photo().pages().size() : 0;
    CUIWindow* const line = UIHelper::CreateNormalWindow(const_cast<CUIXml&>(xml), "main:pages", m_panel);
    const float gap = xml.ReadAttribFlt("main:pages", 0, "gap", 2.f);
    const float width = count ? (line->GetWidth() - gap * float(count - 1)) / float(count) : 0.f;
    for (size_t i = 0; i < count; ++i)
    {
        CUIShape* const mark = UIHelper::CreateShape(const_cast<CUIXml&>(xml), "main:pages:mark", line);
        mark->SetWndPos({float(i) * (width + gap), 0.f});
        mark->SetWidth(width);
        m_pages.push_back(mark);
    }
}

void CUIPhotoWnd::ShowPage()
{
    const ui::Photo& model = ui::photo();
    const u32 page = model.page.Get();
    if (model.pages)
    {
        if (const xr_vector<shared_str> pages = model.pages(); page < pages.size())
            m_page_name->SetTextST(pages[page].c_str());
    }
    for (size_t i = 0; i < m_pages.size(); ++i)
        UITheme::Color(i == page ? "accent" : "tick_off", m_pages[i]->style.Edit().fill);
    m_chosen = 0;
    ShowRows();
}

void CUIPhotoWnd::ShowRows()
{
    const ui::List<ui::PhotoRow>& rows = ui::photo().rows;
    m_chosen = std::min(m_chosen, rows.Empty() ? 0 : rows.Size() - 1);
    // A page longer than the panel follows the chosen row.
    const size_t top = m_chosen >= m_rows.size() ? m_chosen - m_rows.size() + 1 : 0;
    for (size_t i = 0; i < m_rows.size(); ++i)
        m_rows[i]->Take(top + i < rows.Size() ? &rows[top + i] : nullptr, top + i == m_chosen);
}

void CUIPhotoWnd::ShowPanel()
{
    const bool shown = ui::photo().panel.Get();
    m_panel->Show(shown);
    m_frame->helps = shown;
    m_held = 0;
}

void CUIPhotoWnd::ShowHints()
{
    const bool pad = UIPadGlyph::InUse();
    if (!HintStrip() || (pad == m_pad && !SaidInstead().empty()))
        return;
    m_pad = pad;
    SayInstead({{.key = pad ? int(XR_CONTROLLER_BUTTON_X) : GetActionDik(kSCREENSHOT, 0), .words = "st_photo_hint_shoot", .order = 0},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_BACK) : SDL_SCANCODE_T, .words = "st_photo_hint_time", .order = 1},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_Y) : SDL_SCANCODE_H, .words = "st_photo_hint_hide", .order = 2},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_B) : SDL_SCANCODE_ESCAPE, .words = "st_pad_back", .order = 3}});
}

void CUIPhotoWnd::Update()
{
    ui::Photo& model = ui::photo();
    if (m_held && Device.dwTimeContinual >= m_repeat_at)
    {
        m_repeat_at = Device.dwTimeContinual + next_repeat;
        Press(m_held);
    }
    m_shown.Show(model);
    m_frame->shut = m_notice_till && m_notice_till - Device.dwTimeContinual > notice_length - shutter_length &&
        Device.dwTimeContinual < m_notice_till;
    if (m_notice_till && Device.dwTimeContinual >= m_notice_till)
        m_notice_till = 0;
    m_notice->Show(m_notice_till != 0);
    ShowHints();
    CUIDialogWnd::Update();
}

bool CUIPhotoWnd::NeedCursor() const { return ui::photo().panel.Get() && !UIPadGlyph::InUse(); }

bool CUIPhotoWnd::OverPanel() const
{
    if (!m_panel || !m_panel->IsShown() || !NeedCursor())
        return false;
    Frect rect;
    m_panel->GetAbsoluteRect(rect);
    return rect.in(GetUICursor().GetCursorPosition());
}

void CUIPhotoWnd::Choose(size_t row)
{
    m_chosen = row + (m_chosen >= m_rows.size() ? m_chosen - m_rows.size() + 1 : 0);
    ShowRows();
}

void CUIPhotoWnd::Turn(int pages)
{
    const int count = int(m_pages.size());
    if (!count)
        return;
    ui::photo().choose_page(u32((int(ui::photo().page.Get()) + pages % count + count) % count));
    m_shown.Show(ui::photo());
    if (ui::Narrator::Reads())
        ui::narrator().Answer(m_page_name->GetText());
}

void CUIPhotoWnd::Step(int rows)
{
    const int count = int(ui::photo().rows.Size());
    if (!count)
        return;
    m_chosen = size_t((int(m_chosen) + rows % count + count) % count);
    ShowRows();
    Tell();
}

void CUIPhotoWnd::Change(int by)
{
    const ui::List<ui::PhotoRow>& rows = ui::photo().rows;
    if (m_chosen >= rows.Size())
        return;
    ui::photo().step(rows[m_chosen].id, by);
    m_shown.Show(ui::photo());
    Tell();
}

void CUIPhotoWnd::Act()
{
    const ui::List<ui::PhotoRow>& rows = ui::photo().rows;
    if (m_chosen >= rows.Size())
        return;
    if (rows[m_chosen].kind == ui::PhotoRow::Kind::Act)
        ui::photo().act(rows[m_chosen].id);
    else if (rows[m_chosen].kind != ui::PhotoRow::Kind::Scale)
        Change(1);
}

void CUIPhotoWnd::Tell() const
{
    const ui::List<ui::PhotoRow>& rows = ui::photo().rows;
    if (ui::Narrator::Reads() && m_chosen < rows.Size())
        ui::narrator().Answer(rows[m_chosen].caption + ". " + rows[m_chosen].words);
}

bool CUIPhotoWnd::OnKeyboardAction(int key, EUIMessages action)
{
    if (action == WINDOW_KEY_RELEASED && key == m_held)
        m_held = 0;
    if (action != WINDOW_KEY_PRESSED || !IR_process())
        return true;
    if (repeats(key))
    {
        m_held = key;
        m_repeat_at = Device.dwTimeContinual + first_repeat;
    }
    Press(key);
    return true;
}

bool CUIPhotoWnd::OnControllerAction(int, const ControllerAxisState&, EUIMessages) { return true; }

bool CUIPhotoWnd::OnMouseAction(float x, float y, EUIMessages action)
{
    const bool over = OverPanel();
    if (CUIDialogWnd::OnMouseAction(x, y, action))
        return true;
    if (over)
    {
        if (action == WINDOW_LBUTTON_DOWN && (m_back->CursorOverWindow() || m_on->CursorOverWindow()))
            Turn(m_on->CursorOverWindow() ? 1 : -1);
        return true;
    }
    if (action == WINDOW_LBUTTON_DOWN)
        ui::photo().focus({.x = x / UI_BASE_WIDTH, .y = y / UI_BASE_HEIGHT});
    return true;
}

// The way back from a picture without the panel is the panel.
bool CUIPhotoWnd::Press(int key)
{
    ui::Photo& model = ui::photo();
    if (IsBinded(kPHOTO_MODE, key))
    {
        model.close();
        return true;
    }
    if (key >= XR_CONTROLLER_BUTTON_INVALID)
        return PressPad(key);
    const bool panel = model.panel.Get();
    if (key == SDL_SCANCODE_ESCAPE)
    {
        panel ? model.close() : model.toggle_panel();
        return true;
    }
    if (flies(key))
        return false;
    switch (key)
    {
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: panel ? Act() : void(model.shoot()); return true;
    case SDL_SCANCODE_H: model.toggle_panel(); return true;
    case SDL_SCANCODE_T: model.run_or_stop(); return true;
    case SDL_SCANCODE_LEFTBRACKET: model.hasten(-1); return true;
    case SDL_SCANCODE_RIGHTBRACKET: model.hasten(1); return true;
    case SDL_SCANCODE_F:
    {
        const Fvector2 at = NeedCursor() && !OverPanel() ? GetUICursor().GetCursorPosition() : Fvector2{UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f};
        model.focus({.x = at.x / UI_BASE_WIDTH, .y = at.y / UI_BASE_HEIGHT});
        return true;
    }
    default: break;
    }
    if (!panel)
        return false;
    switch (key)
    {
    case SDL_SCANCODE_UP: Step(-1); return true;
    case SDL_SCANCODE_DOWN: Step(1); return true;
    case SDL_SCANCODE_LEFT: Change(-1); return true;
    case SDL_SCANCODE_RIGHT: Change(1); return true;
    case SDL_SCANCODE_PAGEUP: Turn(-1); return true;
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_PAGEDOWN: Turn(1); return true;
    default: return false;
    }
}

bool CUIPhotoWnd::PressPad(int key)
{
    ui::Photo& model = ui::photo();
    const bool panel = model.panel.Get();
    switch (key)
    {
    case XR_CONTROLLER_BUTTON_X: model.shoot(); return true;
    case XR_CONTROLLER_BUTTON_Y: model.toggle_panel(); return true;
    case XR_CONTROLLER_BUTTON_B: panel ? model.close() : model.toggle_panel(); return true;
    case XR_CONTROLLER_BUTTON_BACK: model.run_or_stop(); return true;
    case XR_CONTROLLER_BUTTON_START: model.next_pace(); return true;
    case XR_CONTROLLER_BUTTON_RIGHTSTICK: model.focus({}); return true;
    default: break;
    }
    if (!panel)
        return false;
    switch (key)
    {
    case XR_CONTROLLER_BUTTON_DPAD_UP: Step(-1); return true;
    case XR_CONTROLLER_BUTTON_DPAD_DOWN: Step(1); return true;
    case XR_CONTROLLER_BUTTON_DPAD_LEFT: Change(-1); return true;
    case XR_CONTROLLER_BUTTON_DPAD_RIGHT: Change(1); return true;
    case XR_CONTROLLER_BUTTON_LEFTSHOULDER: Turn(-1); return true;
    case XR_CONTROLLER_BUTTON_RIGHTSHOULDER: Turn(1); return true;
    case XR_CONTROLLER_BUTTON_A: Act(); return true;
    default: return false;
    }
}

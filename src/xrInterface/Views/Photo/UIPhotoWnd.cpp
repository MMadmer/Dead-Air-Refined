// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Photo/UIPhotoWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Stage/Narrator.h"
#include "xrInterface/Stage/UIHintStrip.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/TabControl/UITabButton.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr pcstr layout = "ui_photo.xml";
constexpr float screen_shape = float(UI_BASE_WIDTH) / float(UI_BASE_HEIGHT);

struct PhotoScreenData
{
    u32 first_repeat, next_repeat, notice_length, shutter_length;
    float mark, key, key_gap, shade_margin, row_height, tab_gap;
    void Read(const Tuning::Section& in)
    {
        in(first_repeat, "first_repeat");
        in(next_repeat, "next_repeat");
        in(notice_length, "notice_length");
        in(shutter_length, "shutter_length");
        in(mark, "mark");
        in(key, "key");
        in(key_gap, "key_gap");
        in(shade_margin, "shade_margin");
        in(row_height, "row_height", 1.f);
        in(tab_gap, "tab_gap");
    }
};
const Tuning::Table<PhotoScreenData> g_photo_screen{"engine_photo_screen"};

// A key the player flies by is not a key of the panel. Those of leaning roll the camera while the panel is away.
bool flies(int key)
{
    return std::ranges::any_of(std::array{kFWD, kBACK, kL_STRAFE, kR_STRAFE, kJUMP, kCROUCH, kACCEL, kSPRINT_TOGGLE},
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
        m_mark_size = xml.ReadAttribFlt("frame:mark", 0, "height", g_photo_screen->mark);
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

// Lines of keys with their words, one over another from the lower edge up.
class CUIPhotoKeys final : public CUIWindow
{
public:
    struct Line
    {
        xr_vector<int> keys;
        shared_str words;
        bool operator==(const Line&) const = default;
    };

    CUIPhotoKeys(CUIXml& xml, pcstr path) : CUIWindow("photo_keys")
    {
        CUIXmlInit::InitWindow(xml, path, 0, this);
        m_line = xml.ReadAttribFlt(path, 0, "line", GetHeight());
        m_size = xml.ReadAttribFlt(path, 0, "sign", g_photo_screen->key);
        m_shade = xml.ReadAttribInt(path, 0, "shade", 1) != 0;
    }

    void Show(xr_vector<Line>&& lines) { Change(m_lines, lines); }
    using CUIWindow::Show;

    void Draw() override
    {
        CUIWindow::Draw();
        Frect rect;
        GetAbsoluteRect(rect);
        const float kx = UI().get_current_kx(), between = m_size * g_photo_screen->key_gap * kx;
        for (size_t i = 0; i < m_lines.size(); ++i)
        {
            const Line& line = m_lines[i];
            const pcstr words = line.words ? StringTable().translate(line.words).c_str() : "";
            float width = 0.f;
            for (const int key : line.keys)
                width += key == line.keys.back() ? UIPadGlyph::HintWidth(key, words, m_size) : UIPadGlyph::Width(key, m_size) + between;
            Fvector2 at{rect.lt.x, rect.rb.y - m_line * (float(m_lines.size() - i) - 0.5f)};
            if (const SUIShapeSkin* const shade = m_shade ? UITheme::Skin("hint_shade") : nullptr)
            {
                const float around = g_photo_screen->shade_margin;
                const float half = m_size * 0.5f + around * 0.5f;
                UIShape::Draw(Frect().set(at.x - around * kx, at.y - half, at.x + width + around * kx, at.y + half), shade->looks[SUIShapeSkin::Normal]);
            }
            for (const int key : line.keys)
            {
                UIPadGlyph::DrawHint(key, key == line.keys.back() ? words : "", at, m_size);
                at.x += UIPadGlyph::Width(key, m_size) + between;
            }
        }
    }
    pcstr GetDebugType() override { return "CUIPhotoKeys"; }

private:
    xr_vector<Line> m_lines;
    float m_line, m_size;
    bool m_shade;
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
    m_keys = taken(*this, xr_new<CUIPhotoKeys>(xml, "keys"));
    m_before = taken(*m_panel, xr_new<CUIPhotoKeys>(xml, "main:before"));
    m_after = taken(*m_panel, xr_new<CUIPhotoKeys>(xml, "main:after"));
    m_notice = UIHelper::CreateStatic(xml, "notice", this);
    m_notice->Show(false);
    MakeTabs(xml);

    CUIWindow* const rows = UIHelper::CreateNormalWindow(xml, "main:rows", m_panel);
    const float height = xml.ReadAttribFlt("main:rows", 0, "row_height", g_photo_screen->row_height);
    for (size_t i = 0; i < std::max<size_t>(size_t(rows->GetHeight() / height + 0.01f), 1); ++i)
    {
        auto* const row = taken(*rows, xr_new<CUIPhotoRow>(*this, xml, i));
        row->SetWndPos({row->GetWndPos().x, float(i) * height});
        m_rows.push_back(row);
    }
    m_track = UIHelper::CreateNormalWindow(xml, "main:track", m_panel);
    m_thumb = UIHelper::CreateNormalWindow(xml, "main:thumb", m_panel);
    InitHintStrip(xml);

    ui::Photo& model = ui::photo();
    m_shots = model.shots.Get();
    m_shown.Bind(model.page, [this](u32) { ShowPage(); });
    m_shown.Watch(model.rows, [this] { ShowRows(); });
    m_shown.Bind(model.panel, [this](bool) { ShowPanel(); });
    m_shown.Bind(model.pace, [this](const xr_string& words)
    {
        m_pace = words;
        m_pad.reset();
    });
    m_shown.Bind(model.aspect, [this](float aspect) { m_frame->aspect = aspect; });
    m_shown.Bind(model.guides, [this](ui::PhotoGuides guides) { m_frame->guides = guides; });
    m_shown.Bind(model.focused, [this](bool focused) { m_frame->marked = focused; });
    m_shown.Bind(model.focus_at, [this](const ui::PhotoPoint& at) { m_frame->mark = at; });
    m_shown.Bind(model.shots, [this](u32 shots)
    {
        if (std::exchange(m_shots, shots) != shots)
            m_notice_till = Device.dwTimeContinual + g_photo_screen->notice_length;
    });
    return true;
}

void CUIPhotoWnd::MakeTabs(CUIXml& xml)
{
    m_tabs = xr_new<CUITabControl>();
    m_tabs->SetAutoDelete(true);
    m_panel->AttachChild(m_tabs);
    CUIXmlInit::InitTabControl(xml, "main:tabs", 0, m_tabs);
    m_tabs->SetMessageTarget(this);
    for (const shared_str& page : ui::photo().pages ? ui::photo().pages() : xr_vector<shared_str>{})
    {
        auto* const tab = xr_new<CUITabButton>();
        CUIXmlInit::Init3tButton(xml, "main:tabs:tab", 0, tab);
        tab->m_btn_id = page;
        tab->SetTextST(page.c_str());
        m_tabs->AddItem(tab);
    }
    LayTabs(xml);
}

// The tabs fill the row, each as wide as its words ask.
void CUIPhotoWnd::LayTabs(const CUIXml& xml)
{
    const TABS_VECTOR& tabs = *m_tabs->GetButtonsVector();
    if (tabs.empty())
        return;
    const float gap = xml.ReadAttribFlt("main:tabs", 0, "gap", g_photo_screen->tab_gap);
    const float room = m_tabs->GetWidth() - gap * float(tabs.size() - 1);
    const auto words = [](CUITabButton* tab)
    {
        float width = tab->GetFont()->SizeOf_(tab->GetText());
        UI().ClientToScreenScaledWidth(width);
        return width;
    };
    float all = 0.f;
    for (CUITabButton* const tab : tabs)
        all += words(tab);
    const float spare = std::max(room - all, 0.f) / float(tabs.size()), share = all > room ? room / all : 1.f;
    float x = 0.f;
    for (CUITabButton* const tab : tabs)
    {
        tab->SetWndPos({x, tab->GetWndPos().y});
        tab->SetWidth(words(tab) * share + spare);
        x += tab->GetWidth() + gap;
    }
}

void CUIPhotoWnd::SendMessage(CUIWindow* from, s16 message, void* data)
{
    if (from == m_tabs && message == TAB_CHANGED)
    {
        if (const int page = m_tabs->GetActiveIndex(); page >= 0 && u32(page) != ui::photo().page.Get())
            ui::photo().choose_page(u32(page));
        return;
    }
    CUIDialogWnd::SendMessage(from, message, data);
}

void CUIPhotoWnd::ShowPage()
{
    if (const u32 page = ui::photo().page.Get(); page < m_tabs->GetTabsCount())
        m_tabs->SetActiveTabByIndex(page);
    m_chosen = m_top = 0;
    ShowRows();
}

void CUIPhotoWnd::ShowRows()
{
    const ui::List<ui::PhotoRow>& rows = ui::photo().rows;
    const size_t seen = m_rows.size(), all = rows.Size();
    m_chosen = std::min(m_chosen, all ? all - 1 : 0);
    m_top = std::min(m_top, all > seen ? all - seen : 0);
    for (size_t i = 0; i < seen; ++i)
        m_rows[i]->Take(m_top + i < all ? &rows[m_top + i] : nullptr, m_top + i == m_chosen);

    m_track->Show(all > seen);
    m_thumb->Show(all > seen);
    if (all > seen)
    {
        const float part = m_track->GetHeight() / float(all);
        m_thumb->SetHeight(part * float(seen));
        m_thumb->SetWndPos({m_track->GetWndPos().x, m_track->GetWndPos().y + part * float(m_top)});
    }
}

void CUIPhotoWnd::ShowPanel()
{
    const bool shown = ui::photo().panel.Get();
    m_panel->Show(shown);
    m_keys->Show(shown);
    HintStrip()->Show(shown);
    m_frame->helps = shown;
    m_held = 0;
}

// What flies the camera and leads the panel stands at the left, what the mode does at the right.
void CUIPhotoWnd::ShowKeys()
{
    const bool pad = UIPadGlyph::InUse();
    if (m_pad == pad)
        return;
    m_pad = pad;
    using Lines = xr_vector<CUIPhotoKeys::Line>;
    m_before->Show(Lines{{{pad ? int(XR_CONTROLLER_BUTTON_LEFTSHOULDER) : SDL_SCANCODE_Q}}});
    m_after->Show(Lines{{{pad ? int(XR_CONTROLLER_BUTTON_RIGHTSHOULDER) : SDL_SCANCODE_E}}});
    if (pad)
        m_keys->Show(Lines{{{XR_CONTROLLER_AXIS_LEFT}, "st_photo_key_move"}, {{XR_CONTROLLER_AXIS_RIGHT}, "st_photo_key_turn"},
            {{XR_CONTROLLER_AXIS_TRIGGER_RIGHT, XR_CONTROLLER_AXIS_TRIGGER_LEFT}, "st_photo_key_rise"},
            {{XR_CONTROLLER_BUTTON_X}, "st_photo_key_focus"},
            {{XR_CONTROLLER_BUTTON_DPAD_UP, XR_CONTROLLER_BUTTON_DPAD_DOWN}, "st_photo_key_choose"},
            {{XR_CONTROLLER_BUTTON_DPAD_LEFT, XR_CONTROLLER_BUTTON_DPAD_RIGHT}, "st_photo_key_change"}});
    else
        m_keys->Show(Lines{{{GetActionDik(kFWD, 0), GetActionDik(kL_STRAFE, 0), GetActionDik(kBACK, 0), GetActionDik(kR_STRAFE, 0)}, "st_photo_key_move"},
            {{MOUSE_2}, "st_photo_key_turn"}, {{GetActionDik(kJUMP, 0), GetActionDik(kCROUCH, 0)}, "st_photo_key_rise"},
            {{MOUSE_1}, "st_photo_key_focus"}, {{SDL_SCANCODE_UP, SDL_SCANCODE_DOWN}, "st_photo_key_choose"},
            {{SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}, "st_photo_key_change"}});
    SayInstead({{.key = pad ? int(XR_CONTROLLER_BUTTON_Y) : SDL_SCANCODE_T, .words = "st_photo_hint_time", .order = 0},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_BACK) : SDL_SCANCODE_LEFTBRACKET, .with = pad ? 0 : SDL_SCANCODE_RIGHTBRACKET, .words = m_pace.c_str(), .order = 1},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_START) : GetActionDik(kSCREENSHOT, 0), .words = "st_photo_hint_shoot", .order = 2},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_RIGHTSTICK) : SDL_SCANCODE_TAB, .words = "st_photo_hint_hide", .order = 3},
        {.key = pad ? int(XR_CONTROLLER_BUTTON_B) : SDL_SCANCODE_ESCAPE, .words = "st_photo_hint_leave", .order = 4}});
}

void CUIPhotoWnd::Update()
{
    ui::Photo& model = ui::photo();
    if (m_held && Device.dwTimeContinual >= m_repeat_at)
    {
        m_repeat_at = Device.dwTimeContinual + g_photo_screen->next_repeat;
        Press(m_held);
    }
    m_shown.Show(model);
    m_frame->shut = m_notice_till &&
        m_notice_till - Device.dwTimeContinual > g_photo_screen->notice_length - g_photo_screen->shutter_length &&
        Device.dwTimeContinual < m_notice_till;
    if (m_notice_till && Device.dwTimeContinual >= m_notice_till)
        m_notice_till = 0;
    m_notice->Show(m_notice_till && model.panel.Get());
    ShowKeys();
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
    m_chosen = m_top + row;
    ShowRows();
}

void CUIPhotoWnd::Turn(bool next)
{
    m_tabs->SetNextActiveTab(next, true);
    m_shown.Show(ui::photo());
    if (const int page = m_tabs->GetActiveIndex(); ui::Narrator::Reads() && page >= 0)
        ui::narrator().Answer(m_tabs->GetButtonByIndex(u32(page))->GetText());
}

void CUIPhotoWnd::Step(int rows)
{
    const int count = int(ui::photo().rows.Size());
    if (!count)
        return;
    m_chosen = size_t((int(m_chosen) + rows % count + count) % count);
    m_top = std::clamp(m_top, m_chosen >= m_rows.size() ? m_chosen - m_rows.size() + 1 : 0, m_chosen);
    ShowRows();
    Tell();
}

void CUIPhotoWnd::Scroll(float y)
{
    Frect track;
    m_track->GetAbsoluteRect(track);
    const float middle = (y - track.lt.y) / std::max(track.height(), 1.f) * float(ui::photo().rows.Size());
    m_top = size_t(std::max(std::round(middle - float(m_rows.size()) * 0.5f), 0.f));
    ShowRows();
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
        m_repeat_at = Device.dwTimeContinual + g_photo_screen->first_repeat;
    }
    Press(key);
    return true;
}

bool CUIPhotoWnd::OnControllerAction(int, const ControllerAxisState&, EUIMessages) { return true; }

bool CUIPhotoWnd::OnMouseAction(float x, float y, EUIMessages action)
{
    if (m_scrolls)
    {
        m_scrolls = action != WINDOW_LBUTTON_UP;
        if (action == WINDOW_MOUSE_MOVE)
            Scroll(y);
        return true;
    }
    const bool over = OverPanel();
    if (CUIDialogWnd::OnMouseAction(x, y, action) || action != WINDOW_LBUTTON_DOWN)
        return true;
    if (!over)
        ui::photo().focus(NeedCursor() ? ui::PhotoPoint{.x = x / UI_BASE_WIDTH, .y = y / UI_BASE_HEIGHT} : ui::PhotoPoint{});
    else if (m_track->IsShown() && m_track->CursorOverWindow())
    {
        m_scrolls = true;
        Scroll(y);
    }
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
    case SDL_SCANCODE_TAB: model.toggle_panel(); return true;
    case SDL_SCANCODE_T: model.run_or_stop(); return true;
    case SDL_SCANCODE_LEFTBRACKET: model.hasten(-1); return true;
    case SDL_SCANCODE_RIGHTBRACKET: model.hasten(1); return true;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: panel ? Act() : void(model.shoot()); return true;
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
    case SDL_SCANCODE_Q: Turn(false); return true;
    case SDL_SCANCODE_E: Turn(true); return true;
    default: return false;
    }
}

bool CUIPhotoWnd::PressPad(int key)
{
    ui::Photo& model = ui::photo();
    const bool panel = model.panel.Get();
    switch (key)
    {
    case XR_CONTROLLER_BUTTON_X: model.focus({}); return true;
    case XR_CONTROLLER_BUTTON_Y: model.run_or_stop(); return true;
    case XR_CONTROLLER_BUTTON_B: panel ? model.close() : model.toggle_panel(); return true;
    case XR_CONTROLLER_BUTTON_BACK: model.next_pace(); return true;
    case XR_CONTROLLER_BUTTON_START: model.shoot(); return true;
    case XR_CONTROLLER_BUTTON_RIGHTSTICK: model.toggle_panel(); return true;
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
    case XR_CONTROLLER_BUTTON_LEFTSHOULDER: Turn(false); return true;
    case XR_CONTROLLER_BUTTON_RIGHTSHOULDER: Turn(true); return true;
    case XR_CONTROLLER_BUTTON_A: Act(); return true;
    default: return false;
    }
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Debug/UIDebugMenuWnd.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrInterface/Model/Items.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/TunedLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Services/ModSearch.h"
#include "xrLocalization/Languages.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/TabControl/UITabButton.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <numeric>

namespace
{
struct DebugWindow
{
    u32 dead_color, dead_face, answer_shown;
    float marked_apart, free_right, bar_reach, thumb_least, card_top, card_title_under, card_words;
    int weight_digits, count_tenth_from;
    u32 wheel_rows;
    float row_height, across, gap, largest, tabs_gap, tabs_least, tabs_inset, tab_width;
    void Read(const Tuning::Section& in)
    {
        ui::tuned::Color(in, dead_color, "dead_color");
        in(dead_face, "dead_face", 0, 255);
        in(marked_apart, "marked_apart");
        in(free_right, "free_right");
        in(wheel_rows, "wheel_rows");
        in(bar_reach, "bar_reach");
        in(thumb_least, "thumb_least");
        in(card_top, "card_top");
        in(card_title_under, "card_title_under");
        in(card_words, "card_words");
        in(weight_digits, "weight_digits", 0, 9);
        in(count_tenth_from, "count_tenth_from", 10);
        in(answer_shown, "answer_shown");
        in(row_height, "row_height", 1.f);
        in(across, "across");
        in(gap, "gap");
        in(largest, "largest");
        in(tabs_gap, "tabs_gap");
        in(tabs_least, "tabs_least");
        in(tabs_inset, "tabs_inset");
        in(tab_width, "tab_width");
    }
};
const Tuning::Table<DebugWindow> g_debug_window{"engine_debug_window"};

struct DebugSearch
{
    std::array<float, 3> name, section; // at the start of it, at the start of a word of it, inside it
    float typo, scattered, other_layout, transliterated, whole;
    u32 typo_from, scattered_from;
    void Read(const Tuning::Section& in)
    {
        in(name, "name");
        in(section, "section");
        in(typo, "typo");
        in(typo_from, "typo_from");
        in(scattered, "scattered");
        in(scattered_from, "scattered_from");
        in(other_layout, "other_layout");
        in(transliterated, "transliterated");
        in(whole, "whole");
    }
};
const Tuning::Table<DebugSearch> g_debug_search{"engine_debug_search"};

// ---- the search ----------------------------------------------------------------------------------------------------
// Every word of the query has to match the game name (the start of a word of it, inside it, or one typo away -
// ModSearch's rule) or the internal name (its start, the start of a part after an underscore, inside it, or its
// letters in order), in the layout it was typed in or in the one of a language of the game (Latin "fr47" finds "ak47"
// typed with the Russian layout on).

// What the keys of the keyboard on the screen (Localization::Keyboard) write in the Latin layout of a real one.
constexpr std::u32string_view kLatinKeys[] = {U"1234567890-=", U"qwertyuiop[]", U"asdfghjkl;'`", U"zxcvbnm,./"};
static_assert(std::size(kLatinKeys) == Localization::Keyboard::Rows);

// The words with the letters of one layout as the same keys write them in the other one, in both directions.
xr_vector<std::u32string> in_other_layouts(const std::u32string_view word)
{
    xr_vector<std::u32string> found;
    for (const Localization::Language& language : Localization::languages())
    {
        const auto as_the_other = [&keys = language.keyboard.keys](const char32_t c)
        {
            for (size_t row = 0; row < std::size(kLatinKeys); ++row)
                for (size_t column = 0; column < kLatinKeys[row].size(); ++column)
                {
                    const char32_t latin = kLatinKeys[row][column], own = keys[row][column];
                    if (own >= 0x80 && (c == latin || c == own))
                        return c == own ? latin : ModSearch::Fold(own);
                }
            return c;
        };
        std::u32string typed(word);
        std::ranges::transform(typed, typed.begin(), as_the_other);
        if (typed != word)
            found.push_back(std::move(typed));
    }
    return found;
}

// Cyrillic typed for a Latin internal name, letter by letter ("medkit" spelt in Cyrillic finds it); lower case.
std::u32string transliterate(const std::u32string_view word)
{
    static constexpr std::u32string_view kLatin[32] = {U"a", U"b", U"v", U"g", U"d", U"e", U"zh", U"z", U"i", U"y", U"k",
        U"l", U"m", U"n", U"o", U"p", U"r", U"s", U"t", U"u", U"f", U"h", U"c", U"ch", U"sh", U"sch", U"", U"y", U"", U"e",
        U"yu", U"ya"};
    std::u32string out;
    for (const char32_t c : word)
    {
        if (c >= 0x430 && c <= 0x44F)
            out += kLatin[c - 0x430];
        else
            out += c == 0x451 ? U'e' : c;
    }
    return out;
}

std::u32string in_small(const std::string_view text)
{
    std::u32string out;
    for (size_t at = 0; at < text.size();)
    {
        const char32_t c = NextCharacter(text, at);
        out += c < 0x10000 ? char32_t(LowerOf(char16_t(c))) : c;
    }
    return out;
}

// An internal name is in ASCII.
const xr_string& internal_name(const ui::DebugRow& row) { return row.section.empty() ? row.key : row.section; }

bool subsequence(std::u32string_view text, std::u32string_view word)
{
    size_t at = 0;
    for (const char32_t c : word)
    {
        at = text.find(c, at);
        if (at == text.npos)
            return false;
        ++at;
    }
    return true;
}

float word_score(std::u32string_view name, std::u32string_view sec, std::u32string_view word)
{
    const DebugSearch& points = *g_debug_search;
    float best = 0.f;
    if (const size_t at = name.find(word); at != name.npos)
        best = std::max(best, at == 0 ? points.name[0] : name[at - 1] == U' ' ? points.name[1] : points.name[2]);
    if (const size_t at = sec.find(word); at != sec.npos)
        best = std::max(best, at == 0 ? points.section[0] : sec[at - 1] == U'_' ? points.section[1] : points.section[2]);
    if (best > 0.f)
        return best;
    // one typo in a long word of the name
    if (word.size() >= points.typo_from)
    {
        const xr_vector<std::u32string> one{std::u32string(word)};
        ModSearch::Fields fields;
        fields.name = name;
        if (ModSearch::Score(one, fields) > 0.f)
            return points.typo;
    }
    if (word.size() >= points.scattered_from && subsequence(sec, word))
        return points.scattered;
    return 0.f;
}

// 0: no match
float entry_score(std::u32string_view name, std::u32string_view sec, const xr_vector<std::u32string>& words,
    std::u32string_view whole)
{
    const DebugSearch& points = *g_debug_search;
    float total = 0.f;
    for (const std::u32string& word : words)
    {
        float s = word_score(name, sec, word);
        if (s <= 0.f)
        {
            for (const std::u32string& other : in_other_layouts(word))
                s = std::max(s, points.other_layout * word_score(name, sec, other));
        }
        if (s <= 0.f)
            s = points.transliterated * word_score(name, sec, transliterate(word));
        if (s <= 0.f)
            return 0.f;
        total += s;
    }
    if (whole == sec || whole == name)
        total += points.whole;
    return total;
}

// QA's commands for the open window.
xr_vector<xr_string>& debug_commands()
{
    static xr_vector<xr_string> queue;
    return queue;
}

float width_of_words(CUIStatic& window)
{
    float width = window.GetFont()->SizeOf_(window.GetText());
    UI().ClientToScreenScaledWidth(width);
    return width;
}

template <class Window>
Window* part_of(CUIWindow* parent, Window* window)
{
    window->SetAutoDelete(true);
    parent->AttachChild(window);
    return window;
}

// The picture of a thing whole in the box, its cells not higher than `cell`; 0: as large as the box lets them be.
void show_item(CUIItemIcon& icon, const ui::ItemView& view, const Frect& box, float cell)
{
    icon.SetWndRect(box);
    icon.Show(view, false, cell);
}

// The face covers its box: what is over is cut off below or at both sides.
void cover_face(CUIStatic& window, const ui::DebugFace& face, const Frect& box)
{
    window.SetWndRect(box);
    window.InitTexture(face.texture.c_str(), false);
    window.SetStretchTexture(true);
    Frect piece = face.piece.width() > 0.f ? face.piece : window.GetTextureRect();
    if (piece.width() <= 0.f || piece.height() <= 0.f)
        return;
    const float wanted = box.width() / UI().get_current_kx() / box.height();
    if (piece.width() > piece.height() * wanted)
    {
        const float over = (piece.width() - piece.height() * wanted) * 0.5f;
        piece.lt.x += over;
        piece.rb.x -= over;
    }
    else
        piece.rb.y = piece.lt.y + piece.width() / wanted;
    window.SetTextureRect(piece);
}
} // namespace

// A button that is on or off by the word of the window and not by a click.
class CUIDebugToggle final : public CUI3tButton
{
public:
    UIShown<bool> on{this};

    pcstr GetDebugType() override { return "CUIDebugToggle"; }

protected:
    u8 ShapeLook() const override { return on && IsEnabled() ? u8(SUIShapeSkin::Checked) : CUI3tButton::ShapeLook(); }
};

// ---- the list ------------------------------------------------------------------------------------------------------
class CUIDebugRow final : public CUIWindow
{
public:
    CUIDebugRow(CUIDebugMenuWnd& owner, CUIXml& xml, pcstr path);
    ~CUIDebugRow() override { UI().Focus().UnregisterFocusable(this); }

    // The row of that number in the list; none empties the place.
    void Take(const ui::DebugRow* row, size_t shown, bool chosen, bool last);
    size_t Shown() const { return m_shown; }

    bool OnMouseDown(int button) override;
    bool OnDbClick() override;
    void OnFocusReceive() override;
    pcstr GetDebugType() override { return "CUIDebugRow"; }

protected:
    u8 ShapeLook() const override
    {
        return m_chosen ? SUIShapeSkin::Checked : CursorOverWindow() ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal;
    }

private:
    CUIDebugMenuWnd& m_owner;
    size_t m_shown{size_t(-1)};
    UIShown<bool> m_chosen{this};

    CUIItemIcon* m_picture;
    CUIStatic* m_face;
    CUIShape* m_sign;
    CUIStatic *m_name, *m_section, *m_badge, *m_note, *m_alone;
    CUIWindow *m_check, *m_check_on, *m_now, *m_dead, *m_rule;
    Frect m_picture_box;
    Fvector2 m_name_at;
    float m_bare; // where a name without a picture begins
    float m_check_x;
    bool m_marks{};
    float m_right;
    shared_str m_item;
    bool m_pictured{};
    u32 m_name_color, m_dead_color;
};

CUIDebugRow::CUIDebugRow(CUIDebugMenuWnd& owner, CUIXml& xml, pcstr path) : CUIWindow("debug_row"), m_owner(owner)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string256 node;
    const auto at = [&](pcstr name) { return strconcat(sizeof(node), node, path, ":", name); };
    const auto words = [&](pcstr name) { return UIHelper::CreateStatic(xml, at(name), this, false); };

    m_picture = part_of(this, xr_new<CUIItemIcon>("picture"));
    CUIXmlInit::InitStatic(xml, at("picture"), 0, m_picture);
    m_picture_box = m_picture->GetWndRect();
    m_face = words("face");
    m_sign = UIHelper::CreateShape(xml, at("sign"), this);
    m_name = words("name");
    m_section = words("sec");
    m_badge = words("badge");
    m_note = words("note");
    m_alone = words("alone");
    m_check = UIHelper::CreateNormalWindow(xml, at("check"), this);
    m_check_on = UIHelper::CreateNormalWindow(xml, at("check_on"), this);
    m_now = UIHelper::CreateNormalWindow(xml, at("now"), this);
    m_dead = UIHelper::CreateNormalWindow(xml, at("dead"), this);
    m_rule = UIHelper::CreateNormalWindow(xml, at("rule"), this);

    m_name->SetEllipsis(true);
    if (m_section)
        m_section->SetEllipsis(true);
    m_name_at = m_name->GetWndPos();
    m_name_color = m_name->GetTextColor();
    m_dead_color = g_debug_window->dead_color;
    UITheme::Color("text_muted", m_dead_color);
    m_bare = xml.ReadAttribFlt(path, 0, "bare", m_name_at.x);
    m_check_x = m_check->GetWndPos().x;
    m_right = m_alone->GetWndRect().rb.x;
    UI().Focus().RegisterFocusable(this);
}

void CUIDebugRow::Take(const ui::DebugRow* row, size_t shown, bool chosen, bool last)
{
    m_shown = row ? shown : size_t(-1);
    Show(row != nullptr);
    if (!row)
        return;
    m_chosen = chosen;
    m_rule->Show(!last);

    if (m_item != row->item)
    {
        m_item = row->item;
        const auto view = m_item.size() ? ui::items().of_section(m_item) : std::nullopt;
        m_pictured = view.has_value();
        if (view)
            m_picture->Show(*view);
    }
    m_picture->SetVisible(m_pictured);
    const bool faced = !m_pictured && row->face.texture.size();
    m_face->SetVisible(faced);
    if (faced)
    {
        cover_face(*m_face, row->face, m_picture_box);
        m_face->SetTextureColor(row->dead ? color_rgba(255, 255, 255, g_debug_window->dead_face) : 0xFFFFFFFF);
    }
    const bool signed_ = !m_pictured && !faced && row->sign.size();
    m_sign->SetVisible(signed_);
    if (signed_)
    {
        // a cross turned half way is a plus
        SUIShapeStyle& sign = m_sign->style.Edit();
        const bool plus = row->sign == "plus";
        sign.kind = plus ? SUIShapeStyle::Kind::Cross : UIShape::ParseKind(row->sign.c_str(), SUIShapeStyle::Kind::Box);
        sign.turn = plus ? 0.5f : 0.f;
    }

    // The right end: a switch, a mark, or a state over a note; one of these two alone stands in the middle.
    const bool alone = row->badge.empty() != row->note.empty() || !m_badge;
    // A box to mark it stands at the left, one that switches it at the right.
    m_marks = row->mark.has_value();
    const std::optional<bool> box = m_marks ? row->mark : row->on;
    for (CUIWindow* part : {m_check, m_check_on})
    {
        part->SetVisible(box == (part == m_check_on));
        part->SetWndPos({m_marks ? m_bare : m_check_x, part->GetWndPos().y});
    }
    m_now->SetVisible(!row->on && row->now);
    m_dead->SetVisible(!row->on && !row->now && row->dead);
    const bool marked = row->on || row->now || row->dead;
    float right = marked ? m_check_x : m_right;
    const auto show_end = [&](CUIStatic* window, const xr_string& text, bool visible)
    {
        if (!window)
            return;
        visible = visible && !marked && !text.empty();
        window->SetVisible(visible);
        if (!visible)
            return;
        window->SetText(text.c_str());
        right = std::min(right, m_right - width_of_words(*window));
    };
    show_end(m_alone, row->badge.empty() ? row->note : row->badge, alone);
    show_end(m_badge, row->badge, !alone);
    show_end(m_note, row->note, !alone);

    const bool two = m_section && !row->section.empty() && row->section != row->name;
    const float left = m_pictured || faced || signed_ ? m_name_at.x :
        m_marks ? m_bare * g_debug_window->marked_apart + m_check->GetWidth() :
                  m_bare;
    const float width = right - left - m_bare * g_debug_window->free_right;
    m_name->SetWndPos({left, two || !m_section ? m_name_at.y : (GetHeight() - m_name->GetHeight()) * 0.5f});
    m_name->SetWidth(width);
    m_name->SetText(row->name.c_str());
    m_name->SetTextColor(row->dead ? m_dead_color : m_name_color);
    if (m_section)
    {
        m_section->SetVisible(two);
        m_section->SetWndPos({left, m_section->GetWndPos().y});
        m_section->SetWidth(width);
        m_section->SetText(row->section.c_str());
    }
}

bool CUIDebugRow::OnMouseDown(int button)
{
    if (button != MOUSE_1 || m_shown == size_t(-1))
        return CUIWindow::OnMouseDown(button);
    if (Frect name; m_marks && !UIPadGlyph::InUse() && (m_name->GetAbsoluteRect(name), GetUICursor().GetCursorPosition().x < name.lt.x))
    {
        m_owner.OnRowMarked(m_shown);
        return true;
    }
    // the gamepad chose it by stepping on it: its button is the deed
    m_owner.OnRowClicked(m_shown, m_chosen && UIPadGlyph::InUse());
    return true;
}

bool CUIDebugRow::OnDbClick()
{
    if (m_shown != size_t(-1))
        m_owner.OnRowClicked(m_shown, true);
    return true;
}

void CUIDebugRow::OnFocusReceive()
{
    CUIWindow::OnFocusReceive();
    if (m_shown != size_t(-1) && !m_chosen && UIPadGlyph::InUse() && UI().Focus().Stepping())
        m_owner.OnRowClicked(m_shown, false);
}

// As many rows as its height holds, filled from the entries under the scroll position: thousands of items cost the rows
// on the screen and no more. Rows without pictures and inner names are lower.
class CUIDebugList final : public CUIWindow
{
public:
    CUIDebugList(CUIDebugMenuWnd& owner, CUIXml& xml);

    const xr_vector<CUIDebugRow*>& Rows() const { return m_rows[m_low]; }
    size_t Visible() const { return Rows().size(); }
    size_t Top() const { return m_top; }
    void SetLow(bool low);
    void SetTotal(size_t total) { m_total = total; }
    void SetTop(size_t top);
    // By as little as shows the row of that number.
    void Reach(size_t shown);

    void OnMouseScroll(float direction) override;
    bool OnMouseAction(float x, float y, EUIMessages action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages action) override;
    pcstr GetDebugType() override { return "CUIDebugList"; }

private:
    size_t MaxTop() const { return m_total > Visible() ? m_total - Visible() : 0; }
    void DragTo(float y);

    CUIDebugMenuWnd& m_owner;
    xr_vector<CUIDebugRow*> m_rows[2]; // tall and low
    bool m_low{};
    CUIWindow *m_track, *m_thumb;
    size_t m_total{}, m_top{};
    bool m_dragged{};
};

CUIDebugList::CUIDebugList(CUIDebugMenuWnd& owner, CUIXml& xml) : CUIWindow("debug_list"), m_owner(owner)
{
    CUIXmlInit::InitWindow(xml, "main:list", 0, this);
    static constexpr std::pair<pcstr, pcstr> kinds[] = {
        {"main:list:row", "row_height"}, {"main:list:row_low", "low_height"}};
    for (size_t kind = 0; kind != std::size(kinds); ++kind)
    {
        const auto [path, attribute] = kinds[kind];
        const float height = xml.ReadAttribFlt("main:list", 0, attribute, g_debug_window->row_height);
        const size_t count = std::max<size_t>(size_t(GetHeight() / height), 1);
        for (size_t i = 0; i != count; ++i)
        {
            auto* row = part_of(this, xr_new<CUIDebugRow>(owner, xml, path));
            row->SetWndPos({row->GetWndPos().x, float(i) * height});
            row->Show(false);
            m_rows[kind].push_back(row);
        }
    }
    m_track = UIHelper::CreateNormalWindow(xml, "main:list:track", this);
    m_thumb = UIHelper::CreateNormalWindow(xml, "main:list:thumb", this);
}

void CUIDebugList::SetLow(bool low)
{
    if (m_low == low)
        return;
    for (CUIDebugRow* row : Rows())
        row->Take(nullptr, 0, false, false);
    m_low = low;
}

void CUIDebugList::SetTop(size_t top)
{
    m_top = std::min(top, MaxTop());
    const bool needed = m_total > Visible();
    m_track->Show(needed);
    m_thumb->Show(needed);
    if (!needed)
        return;
    const float whole = m_track->GetHeight();
    const float length = std::max(whole * float(Visible()) / float(m_total), g_debug_window->thumb_least);
    m_thumb->SetHeight(length);
    const float along = float(m_top) / float(MaxTop());
    m_thumb->SetWndPos({m_thumb->GetWndPos().x, m_track->GetWndPos().y + (whole - length) * along});
}

void CUIDebugList::Reach(size_t shown)
{
    if (shown < m_top)
        SetTop(shown);
    else if (shown >= m_top + Visible())
        SetTop(shown + 1 - Visible());
}

void CUIDebugList::OnMouseScroll(float direction)
{
    const size_t step = g_debug_window->wheel_rows;
    if (direction == float(WINDOW_MOUSE_WHEEL_UP))
        SetTop(m_top > step ? m_top - step : 0);
    else if (direction == float(WINDOW_MOUSE_WHEEL_DOWN))
        SetTop(m_top + step);
    m_owner.OnListScrolled();
}

void CUIDebugList::DragTo(float y)
{
    const float along = std::clamp((y - m_track->GetWndPos().y) / std::max(m_track->GetHeight(), 1.f), 0.f, 1.f);
    SetTop(size_t(along * float(MaxTop()) + 0.5f));
    m_owner.OnListScrolled();
}

bool CUIDebugList::OnMouseAction(float x, float y, EUIMessages action)
{
    if (m_dragged)
    {
        if (action == WINDOW_MOUSE_MOVE)
            DragTo(y);
        if (action == WINDOW_LBUTTON_UP || !pInput->iGetAsyncKeyState(MOUSE_1))
        {
            m_dragged = false;
            GetParent()->SetCapture(this, false);
        }
        return true;
    }
    // the bar is thin: a little beside it is it too
    if ((action == WINDOW_LBUTTON_DOWN || action == WINDOW_LBUTTON_DB_CLICK) && m_track->IsShown() &&
        x >= m_track->GetWndPos().x - m_track->GetWidth() * g_debug_window->bar_reach)
    {
        m_dragged = true;
        GetParent()->SetCapture(this, true);
        DragTo(y);
        return true;
    }
    return CUIWindow::OnMouseAction(x, y, action);
}

// A step of the gamepad past the last row in sight moves the list under the focus.
bool CUIDebugList::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages action)
{
    if (action == WINDOW_KEY_PRESSED && !fis_zero(state.y) && m_total > Visible() &&
        GetBindedAction(axis, EKeyContext::UI) == kUI_MOVE)
    {
        const bool up = state.y < 0.f;
        CUIDebugRow* edge = up ? Rows().front() : Rows().back();
        if (UI().Focus().GetFocused() == edge && (up ? m_top > 0 : m_top < MaxTop()))
        {
            SetTop(up ? m_top - 1 : m_top + 1);
            m_owner.OnListScrolled();
            m_owner.OnRowClicked(edge->Shown(), false);
            return true;
        }
    }
    return CUIWindow::OnControllerAction(axis, state, action);
}

// ---- the card's pictures -------------------------------------------------------------------------------------------
// A piece of the level's map round a point.
class CUIDebugPlace final : public CUIWindow
{
public:
    explicit CUIDebugPlace(CUIXml& xml) : CUIWindow("debug_place")
    {
        CUIXmlInit::InitWindow(xml, "main:card:place", 0, this);
        m_across = std::max(xml.ReadAttribFlt("main:card:place", 0, "across", g_debug_window->across), 1.f);
        m_map = part_of(this, xr_new<CUIStatic>("map"));
        m_map->SetStretchTexture(true);
        m_mark = UIHelper::CreateNormalWindow(xml, "main:card:place:mark", this);
    }

    void Take(const ui::DebugCard::Place& place)
    {
        const float kx = UI().get_current_kx();
        const float wide = std::max(place.bounds.width(), 1.f), deep = std::max(place.bounds.height(), 1.f);
        // units to a metre; a small level fills the box whole
        const float scale = std::max({GetWidth() / kx / m_across, GetWidth() / kx / wide, GetHeight() / deep});
        const Fvector2 size{wide * scale * kx, deep * scale};
        const Fvector2 at{(place.at.x - place.bounds.lt.x) * scale * kx, (place.bounds.rb.y - place.at.y) * scale};
        const Fvector2 corner{std::clamp(GetWidth() * 0.5f - at.x, GetWidth() - size.x, 0.f),
            std::clamp(GetHeight() * 0.5f - at.y, GetHeight() - size.y, 0.f)};
        m_map->InitTexture(place.texture.c_str(), false);
        m_map->SetWndPos(corner);
        m_map->SetWndSize(size);
        m_mark->SetWndPos({corner.x + at.x - m_mark->GetWidth() * 0.5f, corner.y + at.y - m_mark->GetHeight()});
    }

    void Draw() override
    {
        Frect rect;
        GetAbsoluteRect(rect);
        UI().PushScissor(rect);
        CUIWindow::Draw();
        UI().PopScissor();
    }

    pcstr GetDebugType() override { return "CUIDebugPlace"; }

private:
    CUIStatic* m_map;
    CUIWindow* m_mark;
    float m_across; // metres of the level across the box
};

// What a set is made of, laid as in the bag: each thing in the first place it fits.
class CUIDebugThings final : public CUIWindow
{
public:
    CUIDebugThings(CUIXml& xml, const xr_vector<ui::DebugCard::Thing>& things, float room) : CUIWindow("debug_things")
    {
        CUIXmlInit::InitWindow(xml, "main:card:body:things", 0, this);
        const float kx = UI().get_current_kx(), cell = GetHeight();
        const int columns = std::max(int(room / (cell * kx) + 0.01f), 1);
        xr_vector<u8> taken;
        for (const ui::DebugCard::Thing& thing : things)
        {
            const auto view = ui::items().of_section(thing.section);
            if (!view)
                continue;
            const int wide = std::clamp(view->size.x, 1, columns), high = std::max(view->size.y, 1);
            const auto free_at = [&](int column, int row)
            {
                for (int y = row; y != row + high; ++y)
                    for (int x = column; x != column + wide; ++x)
                        if (const size_t i = size_t(y * columns + x); i < taken.size() && taken[i])
                            return false;
                return true;
            };
            int column = 0, row = 0;
            while (!free_at(column, row))
                if (++column + wide > columns)
                {
                    column = 0;
                    ++row;
                }
            taken.resize(std::max(taken.size(), size_t((row + high) * columns)));
            for (int y = row; y != row + high; ++y)
                std::fill_n(taken.begin() + y * columns + column, wide, u8(1));

            Frect box;
            box.lt.set(float(column) * cell * kx, float(row) * cell);
            box.rb.set(float(column + wide) * cell * kx, float(row + high) * cell);
            show_item(*part_of(this, xr_new<CUIItemIcon>("thing")), *view, box, cell);
            if (thing.count > 1)
            {
                CUIStatic* count = UIHelper::CreateStatic(xml, "main:card:body:things:count", this);
                count->SetWndPos({box.rb.x - count->GetWidth(), box.rb.y - count->GetHeight()});
                string32 words;
                xr_sprintf(words, "%d", thing.count);
                count->SetText(words);
            }
        }
        const int rows = std::max(int(taken.size()) / columns, 1);
        SetWndSize({float(columns) * cell * kx, float(rows) * cell});
        if (SUIShapeSkin* skin = GetShapeSkin())
        {
            skin->looks[SUIShapeSkin::Normal].fraction = float(columns);
            skin->looks[SUIShapeSkin::Normal].every = float(rows);
        }
    }

    pcstr GetDebugType() override { return "CUIDebugThings"; }
};

// ---- the window ----------------------------------------------------------------------------------------------------
CUIDebugMenuWnd::CUIDebugMenuWnd() : CUIDialogWnd("CUIDebugMenuWnd") {}
CUIDebugMenuWnd::~CUIDebugMenuWnd() = default;

bool CUIDebugMenuWnd::Init()
{
    m_xml = std::make_unique<CUIXml>();
    CUIXml& xml = *m_xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_debug_menu.xml", false) ||
        !xml.NavigateToNode("main:card:place", 0))
    {
        Msg("! [debug menu] ui_debug_menu.xml is missing or is of an older game: the menu stays closed");
        return false;
    }
    CUIXmlInit::InitWindow(xml, "main", 0, this);
    StayAwake(true);

    m_close = UIHelper::Create3tButton(xml, "main:close", this);
    m_categories = UIHelper::CreateScrollView(xml, "main:cats", this);
    m_search = UIHelper::CreateEditBox(xml, "main:search", this);
    UIHelper::CreateNormalWindow(xml, "main:search_icon", this);
    m_search_clear = UIHelper::Create3tButton(xml, "main:search_clear", this);
    m_list = part_of(this, xr_new<CUIDebugList>(*this, xml));
    m_list_status = UIHelper::CreateStatic(xml, "main:list_status", this);
    MakeCard(xml);
    InitHintStrip(xml, "main:hint_strip");

    MakeTabs();
    if (m_tabs.empty())
        Msg("! [debug menu] no script gives it a tab: the menu stays closed");
    return !m_tabs.empty();
}

void CUIDebugMenuWnd::MakeCard(CUIXml& xml)
{
    CardParts& c = m_card;
    c.all = UIHelper::CreateNormalWindow(xml, "main:card", this);
    c.gap = xml.ReadAttribFlt("main:card", 0, "gap", g_debug_window->gap);

    c.picture = part_of(c.all, xr_new<CUIItemIcon>("picture"));
    CUIXmlInit::InitStatic(xml, "main:card:picture", 0, c.picture);
    c.picture_box = c.picture->GetWndRect();
    c.largest_cell = xml.ReadAttribFlt("main:card:picture", 0, "largest", g_debug_window->largest);
    c.face = UIHelper::CreateStatic(xml, "main:card:face", c.all);
    c.face_box = c.face->GetWndRect();
    c.place = part_of(c.all, xr_new<CUIDebugPlace>(xml));
    c.place_box = c.place->GetWndRect();

    c.title = UIHelper::CreateStatic(xml, "main:card:title", c.all);
    c.title_small = UIHelper::CreateStatic(xml, "main:card:title_small", c.all);
    c.weight = UIHelper::CreateStatic(xml, "main:card:weight", c.all);
    c.packs = UIHelper::CreateStatic(xml, "main:card:packs", c.all);
    c.sub = UIHelper::CreateStatic(xml, "main:card:sub", c.all);
    c.state = UIHelper::CreateStatic(xml, "main:card:state", c.all);
    c.ammo = UIHelper::CreateStatic(xml, "main:card:ammo", c.all);
    c.rule = UIHelper::CreateNormalWindow(xml, "main:card:rule", c.all);
    c.body = UIHelper::CreateScrollView(xml, "main:card:body", c.all);
    c.foot = UIHelper::CreateNormalWindow(xml, "main:card:foot", c.all);
    c.said = UIHelper::CreateStatic(xml, "main:card:said", c.all);
    c.refused = UIHelper::CreateStatic(xml, "main:card:refused", c.all);
    for (CUIStatic* words : {c.title_small, c.sub, c.ammo, c.said, c.refused})
        words->SetEllipsis(true);

    static constexpr pcstr sides[] = {"main:card:choice_a", "main:card:choice_b"};
    for (size_t i = 0; i != std::size(sides); ++i)
    {
        c.side[i] = part_of(c.all, xr_new<CUIDebugToggle>());
        CUIXmlInit::Init3tButton(xml, sides[i], 0, c.side[i]);
        c.side[i]->SetMessageTarget(this);
    }
    c.minus = UIHelper::Create3tButton(xml, "main:card:count_minus", c.all);
    c.count = UIHelper::CreateEditBox(xml, "main:card:count", c.all);
    c.plus = UIHelper::Create3tButton(xml, "main:card:count_plus", c.all);
    static constexpr pcstr buttons[] = {"main:card:primary", "main:card:second", "main:card:third"};
    for (size_t i = 0; i != std::size(buttons); ++i)
        c.buttons[i] = UIHelper::Create3tButton(xml, buttons[i], c.all);
    for (CUIWindow* button : {c.minus, c.plus, c.buttons[0], c.buttons[1], c.buttons[2]})
        button->SetMessageTarget(this);
    // a layout of before has no node of theirs
    const pcstr quick_node = xml.NavigateToNode("main:card:quick", 0) ? "main:card:quick" : sides[0];
    for (CUIDebugToggle*& quick : c.quick)
    {
        quick = part_of(c.all, xr_new<CUIDebugToggle>());
        CUIXmlInit::Init3tButton(xml, quick_node, 0, quick);
        quick->SetMessageTarget(this);
    }
}

void CUIDebugMenuWnd::MakeTabs()
{
    CUIXml& xml = *m_xml;
    m_tab_row = part_of(this, xr_new<CUITabControl>());
    CUIXmlInit::InitTabControl(xml, "main:tabs", 0, m_tab_row);
    for (const ui::DebugTab& given : ui::debug().tabs())
    {
        m_tabs.emplace_back().id = given.id;
        auto* button = xr_new<CUITabButton>();
        CUIXmlInit::Init3tButton(xml, "main:tabs:tab", 0, button);
        button->m_btn_id = given.id.c_str();
        button->SetText(given.caption.c_str());
        m_tab_row->AddItem(button);
    }
}

// The tabs share the row, none narrower than its words; past that the row moves along with the chosen one.
void CUIDebugMenuWnd::LayTabs()
{
    const auto& buttons = *m_tab_row->GetButtonsVector();
    const CUIXml& xml = *m_xml;
    const float gap = xml.ReadAttribFlt("main:tabs", 0, "gap", g_debug_window->tabs_gap);
    const float least = xml.ReadAttribFlt("main:tabs", 0, "least", g_debug_window->tabs_least);
    const float inset = xml.ReadAttribFlt("main:tabs", 0, "inset", g_debug_window->tabs_inset);
    const float widest = xml.ReadAttribFlt("main:tabs:tab", 0, "width", g_debug_window->tab_width);
    const float room = m_tab_row->GetWidth();
    xr_vector<float> need;
    for (CUITabButton* button : buttons)
        need.push_back(std::max(least, width_of_words(*button) + 2.f * inset));

    size_t first = 0, last = buttons.size();
    float sum = std::accumulate(need.begin(), need.end(), gap * float(need.size()));
    while (sum > room && last - first > 1)
        sum -= gap + (m_tab - first > last - 1 - m_tab ? need[first++] : need[--last]);

    const float even = std::min(widest, room / float(last - first) - gap);
    const bool same =
        std::all_of(need.begin() + first, need.begin() + last, [even](float width) { return width <= even; });
    float x = 0.f;
    for (size_t i = 0; i != buttons.size(); ++i)
    {
        const bool shown = i >= first && i < last;
        const float width = shown ? (same ? even : need[i]) : 0.f;
        // those out of sight stand at the ends of the row: the signs of the buttons that turn it are beside them
        buttons[i]->Show(shown);
        buttons[i]->SetWidth(width);
        buttons[i]->SetWndPos({i < last ? x : x - gap, buttons[i]->GetWndPos().y});
        if (shown)
            x += width + gap;
    }
}

void CUIDebugMenuWnd::BuildTab(Tab& tab)
{
    ui::DebugTable table = ui::debug().build(tab.id);
    tab.built = true;
    tab.all = table.all;
    tab.categories = std::move(table.categories);
    tab.entries.clear();
    tab.entries.reserve(table.rows.size());
    for (ui::DebugRow& row : table.rows)
    {
        Entry& entry = tab.entries.emplace_back();
        entry.row = std::move(row);
        entry.folded_name = ModSearch::Fold(entry.row.name);
        entry.low_section = in_small(internal_name(entry.row));
    }
    if (!tab.all && tab.category == 0 && !tab.categories.empty())
        tab.category = 1;
    tab.category = std::min(tab.category, tab.categories.size());
    // the row chosen before stays chosen
    const auto it = std::ranges::find_if(
        tab.entries, [&tab](const Entry& entry) { return entry.row.key == tab.chosen_key; });
    tab.chosen = it == tab.entries.end() ? None : size_t(it - tab.entries.begin());
}

void CUIDebugMenuWnd::SetTab(size_t index)
{
    if (index >= m_tabs.size())
        return;
    // the query and the count belong to their tab
    if (Tab* old = Current(); old->built)
    {
        old->query = m_search->GetText();
        if (old->card.counts)
            old->count = atoi(m_card.count->GetText());
    }
    m_tab = index;
    Tab& tab = m_tabs[index];
    if (!tab.built)
        BuildTab(tab);
    LayTabs();
    m_search->SetText(tab.query.c_str());
    LayCategories();
    Refilter(true);
    tab.carded = false;
    Describe();
}

// A row per category, "All" first where the tab has it.
void CUIDebugMenuWnd::LayCategories()
{
    m_categories->Clear();
    m_category_rows.clear();
    const Tab& tab = *Current();
    const auto add = [&](pcstr caption)
    {
        auto* row = xr_new<CUIDebugToggle>();
        CUIXmlInit::Init3tButton(*m_xml, "main:cats:cat", 0, row);
        row->SetText(caption);
        row->SetMessageTarget(this);
        m_categories->AddWindow(row, true);
        m_category_rows.push_back(row);
    };
    if (tab.all)
        add(StringTable().translate("st_dbg_all").c_str());
    for (const xr_string& caption : tab.categories)
        add(caption.c_str());
    for (size_t i = 0; i != m_category_rows.size(); ++i)
        m_category_rows[i]->on = (tab.all ? i : i + 1) == tab.category;
    m_categories->ScrollToBegin();
}

void CUIDebugMenuWnd::SetCategory(size_t index)
{
    Tab& tab = *Current();
    tab.category = index;
    for (size_t i = 0; i != m_category_rows.size(); ++i)
        m_category_rows[i]->on = (tab.all ? i : i + 1) == tab.category;
    Refilter(false);
}

// The entries of the category that match the query, the best first; without a query in the order of the script.
void CUIDebugMenuWnd::Refilter(bool keep_top)
{
    Tab& tab = *Current();
    tab.query = m_search->GetText();
    tab.shown.clear();
    const std::u32string folded = ModSearch::Fold(tab.query);
    xr_vector<std::u32string> words;
    for (const std::u32string_view word : ModSearch::Words(folded))
        words.emplace_back(word);
    // the internal names keep their underscores: "wpn_ak" is one word of them
    const std::u32string whole = in_small(tab.query);
    xr_vector<std::u32string> raw;
    for (size_t start = whole.find_first_not_of(U" \t"); start != whole.npos;)
    {
        const size_t end = whole.find_first_of(U" \t", start);
        raw.push_back(whole.substr(start, end == whole.npos ? end : end - start));
        start = end == whole.npos ? end : whole.find_first_not_of(U" \t", end);
    }

    xr_vector<std::pair<float, u32>> scored;
    for (u32 i = 0; i != tab.entries.size(); ++i)
    {
        const Entry& entry = tab.entries[i];
        if (tab.category != 0 && entry.row.category != tab.category)
            continue;
        if (raw.empty())
        {
            tab.shown.push_back(i);
            continue;
        }
        // the folded words for the name, the raw ones for the internal name: either may carry the match
        float score = entry_score(entry.folded_name, entry.low_section, raw, whole);
        if (score <= 0.f && !words.empty())
            score = entry_score(entry.folded_name, entry.low_section, words, whole);
        if (score > 0.f)
            scored.emplace_back(score, i);
    }
    if (!raw.empty())
    {
        // a tie goes to the shorter internal name: the item itself before its scene's or its upgrade's copy
        std::ranges::stable_sort(scored, [&tab](const auto& a, const auto& b)
        {
            if (a.first != b.first)
                return a.first > b.first;
            return tab.entries[a.second].low_section.size() < tab.entries[b.second].low_section.size();
        });
        for (const auto& [score, index] : scored)
            tab.shown.push_back(index);
    }

    m_search_clear->Show(!tab.query.empty());
    m_list->SetLow(!tab.shown.empty() && std::ranges::all_of(tab.shown, [&tab](u32 i)
    {
        const ui::DebugRow& row = tab.entries[i].row;
        return !row.item.size() && !row.face.texture.size() && !row.sign.size() &&
            (row.section.empty() || row.section == row.name);
    }));
    m_list->SetTotal(tab.shown.size());
    m_list->SetTop(keep_top ? tab.top : 0);
    tab.top = m_list->Top();
    m_list_status->SetText(tab.entries.empty() ? StringTable().translate("st_dbg_empty").c_str() :
            tab.shown.empty()                  ? StringTable().translate("st_dbg_nothing_found").c_str() :
                                                 "");
    ShowRows();
}

void CUIDebugMenuWnd::ShowRows()
{
    const Tab& tab = *Current();
    const auto& rows = m_list->Rows();
    for (size_t i = 0; i != rows.size(); ++i)
    {
        const size_t shown = tab.top + i;
        const bool there = shown < tab.shown.size();
        rows[i]->Take(there ? &tab.entries[tab.shown[shown]].row : nullptr, shown,
            there && tab.shown[shown] == tab.chosen, i + 1 == rows.size() || shown + 1 >= tab.shown.size());
    }
}

void CUIDebugMenuWnd::OnListScrolled()
{
    Current()->top = m_list->Top();
    ShowRows();
}

void CUIDebugMenuWnd::OnRowClicked(size_t shown, bool twice)
{
    const Tab& tab = *Current();
    if (shown >= tab.shown.size())
        return;
    Choose(tab.shown[shown], false);
    if (twice)
        Act(0);
}

void CUIDebugMenuWnd::OnRowMarked(size_t shown)
{
    OnRowClicked(shown, false);
    Act(ui::debug_press::mark);
}

void CUIDebugMenuWnd::Choose(size_t entry, bool scroll_to)
{
    Tab& tab = *Current();
    if (entry >= tab.entries.size())
        return;
    const bool another = tab.chosen != entry;
    tab.chosen = entry;
    tab.chosen_key = tab.entries[entry].row.key;
    if (scroll_to)
        if (const auto it = std::ranges::find(tab.shown, u32(entry)); it != tab.shown.end())
        {
            m_list->Reach(size_t(it - tab.shown.begin()));
            tab.top = m_list->Top();
        }
    ShowRows();
    if (!another && tab.carded)
        return;
    tab.carded = false;
    tab.answer = {};
    Describe();
}

void CUIDebugMenuWnd::MoveChoice(int step)
{
    const Tab& tab = *Current();
    if (tab.shown.empty())
        return;
    const auto it = std::ranges::find(tab.shown, u32(tab.chosen));
    const int at = it == tab.shown.end() ? (step > 0 ? -1 : int(tab.shown.size())) : int(it - tab.shown.begin());
    Choose(tab.shown[std::clamp(at + step, 0, int(tab.shown.size()) - 1)], true);
}

void CUIDebugMenuWnd::Describe()
{
    Tab& tab = *Current();
    tab.card = {};
    if (tab.chosen < tab.entries.size())
    {
        const ui::DebugRow& row = tab.entries[tab.chosen].row;
        tab.card = ui::debug().describe(tab.id, row.key);
        if (tab.card.title.empty())
            tab.card.title = row.name;
        // the row has said it
        if (tab.card.sub == row.section)
            tab.card.sub.clear();
    }
    if (!tab.carded)
    {
        const ui::DebugCard& card = tab.card;
        tab.choice = card.choice_default;
        if (card.counts)
            tab.count = card.count_reset ? card.count_default : std::clamp(tab.count, card.count_min, card.count_max);
        m_card.body->ScrollToBegin();
        tab.carded = true;
    }
    else if (tab.card.counts && tab.card.count_reset)
        tab.count = tab.card.count_default; // what the deed has made of it
    ShowCard();
}

void CUIDebugMenuWnd::ShowCard()
{
    Tab& tab = *Current();
    CardParts& c = m_card;
    const bool chosen = tab.chosen < tab.entries.size();
    c.all->Show(chosen);
    if (!chosen)
        return;
    const ui::DebugCard& card = tab.card;

    // What can be done rises from the lower edge.
    float low = c.all->GetHeight();
    const auto rise = [&](bool shown, std::initializer_list<CUIWindow*> abreast)
    {
        for (CUIWindow* part : abreast)
            part->Show(shown);
        if (!shown)
            return;
        low -= c.gap + (*abreast.begin())->GetHeight();
        for (CUIWindow* part : abreast)
            part->SetWndPos({part->GetWndPos().x, low});
    };
    for (size_t i = std::size(c.buttons); i--;)
    {
        c.buttons[i]->SetText(card.buttons[i].c_str());
        rise(!card.buttons[i].empty(), {c.buttons[i]});
    }
    rise(card.counts, {c.minus, c.count, c.plus});
    const size_t quick = std::min(card.quick.size(), std::size(c.quick));
    for (size_t i = 0; i != std::size(c.quick); ++i)
    {
        c.quick[i]->Show(i < quick);
        if (i >= quick)
            continue;
        const float width = c.buttons[0]->GetWidth() / float(quick);
        c.quick[i]->SetText(card.quick[i].c_str());
        c.quick[i]->on = int(i) == card.quick_now;
        c.quick[i]->SetWidth(width);
        c.quick[i]->SetWndPos({c.buttons[0]->GetWndPos().x + width * float(i), low - c.gap - c.quick[i]->GetHeight()});
    }
    if (quick)
        low -= c.gap + c.quick[0]->GetHeight();
    for (size_t i = 0; i != std::size(c.side); ++i)
        c.side[i]->SetText(card.choice[i].c_str());
    rise(!card.choice[0].empty(), {c.side[0], c.side[1]});
    CUIStatic* answer = tab.answer.failed ? c.refused : c.said;
    (tab.answer.failed ? c.said : c.refused)->Show(false);
    answer->SetText(tab.answer.said.c_str());
    rise(!tab.answer.said.empty(), {answer});
    rise(low < c.all->GetHeight(), {c.foot});
    if (card.counts)
        SetCount(tab.count);
    SetSide(tab.choice);

    float y = c.gap * g_debug_window->card_top;
    ShowCardPicture(y, low);

    // The name in the letters it fits in, what it weighs or how many packs come with it at its end.
    c.weight->Show(card.weight > 0.f);
    c.packs->Show(card.packs > 0 && card.weight <= 0.f);
    if (card.weight > 0.f)
        c.weight->SetText(
            StringTable().Format("st_dbg_weight_fmt", ui::decimal(card.weight, g_debug_window->weight_digits).c_str()).c_str());
    if (card.packs > 0)
    {
        string32 packs;
        xr_sprintf(packs, "%d", card.packs);
        c.packs->SetText(packs);
    }
    const bool ended = card.weight > 0.f || card.packs > 0;
    const float room = c.rule->GetWidth() - (ended ? c.weight->GetWidth() : 0.f);
    c.title->SetText(card.title.c_str());
    const bool large = width_of_words(*c.title) <= room;
    c.title->Show(large);
    c.title_small->Show(!large);
    c.title_small->SetText(card.title.c_str());
    for (CUIStatic* title : {c.title, c.title_small})
    {
        title->SetWndPos({title->GetWndPos().x, y});
        title->SetWidth(room);
    }
    c.weight->SetWndPos({c.weight->GetWndPos().x, y});
    c.packs->SetWndPos({c.packs->GetWndPos().x, y});
    y += (large ? c.title : c.title_small)->GetHeight() + c.gap * g_debug_window->card_title_under;

    const auto sink = [&](CUIStatic* part, const xr_string& words)
    {
        part->Show(!words.empty());
        if (words.empty())
            return;
        part->SetText(words.c_str());
        part->SetWndPos({part->GetWndPos().x, y});
        y += part->GetHeight() + c.gap;
    };
    sink(c.sub, card.sub);
    sink(c.state, card.state);
    sink(c.ammo, card.ammo);
    c.rule->Show(!card.ammo.empty());
    if (!card.ammo.empty())
    {
        c.rule->SetWndPos({c.rule->GetWndPos().x, y});
        y += c.rule->GetHeight() + c.gap;
    }
    ShowBody(y, low);
}

// The picture takes what its box asks, as long as the name and a few lines stay under it.
void CUIDebugMenuWnd::ShowCardPicture(float& y, float bottom)
{
    CardParts& c = m_card;
    const ui::DebugCard& card = Current()->card;
    const auto view = card.item.size() ? ui::items().of_section(card.item) : std::nullopt;
    const bool faced = !view && card.face.texture.size();
    const bool placed = !view && !faced && card.place;
    c.picture->SetVisible(view.has_value());
    c.face->SetVisible(faced);
    c.place->SetVisible(placed);
    if (!view && !faced && !placed)
        return;

    Frect box = view ? c.picture_box : faced ? c.face_box : c.place_box;
    box.rb.y = y + std::min(box.height(), bottom - y - c.title->GetHeight() - c.gap * g_debug_window->card_words);
    box.lt.y = y;
    y = box.rb.y + c.gap * g_debug_window->card_top;
    if (view)
        show_item(*c.picture, *view, box, c.largest_cell);
    else if (faced)
        cover_face(*c.face, card.face, box);
    else
    {
        c.place->SetWndRect(box);
        c.place->Take(*card.place);
    }
}

void CUIDebugMenuWnd::ShowBody(float y, float bottom)
{
    CUIScrollView& body = *m_card.body;
    const ui::DebugCard& card = Current()->card;
    const int stood = body.GetCurrentScrollPos();
    body.Clear();
    body.SetWndPos({body.GetWndPos().x, y});
    body.SetHeight(std::max(bottom - y, 0.f));
    if (!card.body.empty())
    {
        auto* words = xr_new<CUIStatic>("words");
        CUIXmlInit::InitStatic(*m_xml, "main:card:body:words", 0, words);
        words->SetText(card.body.c_str());
        words->AdjustHeightToText();
        body.AddWindow(words, true);
    }
    if (!card.things.empty())
        body.AddWindow(xr_new<CUIDebugThings>(*m_xml, card.things, body.GetDesiredChildWidth()), true);
    body.ForceUpdate();
    body.SetScrollPos(stood);
}

void CUIDebugMenuWnd::SetSide(int side)
{
    Tab& tab = *Current();
    tab.choice = std::clamp(side, 0, 1);
    for (int i = 0; i != int(std::size(m_card.side)); ++i)
        m_card.side[i]->on = tab.choice == i;
}

void CUIDebugMenuWnd::SetCount(int count)
{
    Tab& tab = *Current();
    tab.count = std::clamp(count, tab.card.count_min, tab.card.count_max);
    string32 text;
    xr_sprintf(text, "%d", tab.count);
    m_count_shown = text;
    m_card.count->SetText(text);
}

// By the step of the card, or by one and, of a large count, by a tenth.
void CUIDebugMenuWnd::StepCount(int way)
{
    const int now = atoi(m_card.count->GetText());
    const int given = Current()->card.count_step;
    const int tenth_from = g_debug_window->count_tenth_from;
    const int step = given > 0 ? given : now > tenth_from || (now == tenth_from && way > 0) ? now / 10 : 1;
    SetCount(now + way * step);
}

void CUIDebugMenuWnd::Act(const int press)
{
    using namespace ui::debug_press;
    Tab& tab = *Current();
    if (tab.chosen >= tab.entries.size())
        return;
    const bool given = press < quick ? !tab.card.buttons[press].empty() :
        press < mark                 ? size_t(press - quick) < tab.card.quick.size() :
                                       tab.entries[tab.chosen].row.mark.has_value();
    if (!given)
        return;
    if (tab.card.counts)
        SetCount(atoi(m_card.count->GetText()));
    tab.answer = ui::debug().act(tab.id, tab.entries[tab.chosen].row.key, press, tab.count, tab.choice);
    tab.answered_until = Device.dwTimeContinual + g_debug_window->answer_shown;
    if (tab.answer.close)
    {
        HideDialog();
        return;
    }
    if (tab.answer.rebuild)
    {
        BuildTab(tab);
        LayCategories();
        Refilter(true);
    }
    // the card may say something new: a state that changed
    Describe();
}

void CUIDebugMenuWnd::Show(bool status)
{
    inherited::Show(status);
    if (!status)
        return;
    // what is near and what the player holds change while the window is closed
    for (Tab& tab : m_tabs)
    {
        tab.built = false;
        tab.answer = {};
    }
    if (m_tab_row->GetActiveIndex() < 0)
        m_tab_row->SetActiveTabByIndex(0);
    else
        SetTab(m_tab);
    // the gamepad would get its keyboard at once
    m_search->CaptureFocus(!UIPadGlyph::InUse());
}

CUIWindow* CUIDebugMenuWnd::PadEntry()
{
    const Tab& tab = *Current();
    const auto& rows = m_list->Rows();
    const auto it = std::ranges::find_if(rows, [&](const CUIDebugRow* row)
    { return row->Shown() < tab.shown.size() && tab.shown[row->Shown()] == tab.chosen; });
    return it != rows.end() ? *it : tab.shown.empty() ? static_cast<CUIWindow*>(m_search) : rows.front();
}

void CUIDebugMenuWnd::Update()
{
    inherited::Update();

    for (const xr_string& command : std::exchange(debug_commands(), {}))
        Run(command.c_str());

    Tab& tab = *Current();
    if (tab.query != m_search->GetText())
        Refilter(false);
    if (tab.card.counts && m_count_shown != m_card.count->GetText() && !m_card.count->IsInputFocused())
        SetCount(atoi(m_card.count->GetText()));
    if (!tab.answer.said.empty() && Device.dwTimeContinual >= tab.answered_until)
    {
        tab.answer = {};
        if (tab.card.counts)
            tab.count = atoi(m_card.count->GetText());
        ShowCard();
    }
}

void CUIDebugMenuWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (message == TAB_CHANGED && window == m_tab_row)
    {
        SetTab(size_t(m_tab_row->GetActiveIndex()));
        return;
    }
    if (message == BUTTON_CLICKED)
    {
        const CardParts& c = m_card;
        if (window == m_close)
            HideDialog();
        else if (window == m_search_clear)
            m_search->SetText("");
        else if (window == c.minus || window == c.plus)
            StepCount(window == c.plus ? 1 : -1);
        else if (const auto side = std::ranges::find(c.side, window); side != std::end(c.side))
            SetSide(int(side - std::begin(c.side)));
        else if (const auto button = std::ranges::find(c.buttons, window); button != std::end(c.buttons))
            Act(int(button - std::begin(c.buttons)));
        else if (const auto quick = std::ranges::find(c.quick, window); quick != std::end(c.quick))
            Act(ui::debug_press::quick + int(quick - std::begin(c.quick)));
        else if (const auto row = std::ranges::find(m_category_rows, window); row != m_category_rows.end())
            SetCategory(size_t(row - m_category_rows.begin()) + (Current()->all ? 0 : 1));
        else
            inherited::SendMessage(window, message, data);
        return;
    }
    inherited::SendMessage(window, message, data);
}

bool CUIDebugMenuWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (keyboard_action == WINDOW_KEY_PRESSED)
    {
        if (IsBinded(kQUIT, dik) || IsBinded(kDEBUG_MENU, dik))
        {
            HideDialog();
            return true;
        }
        const int page = int(m_list->Visible());
        switch (dik)
        {
        case SDL_SCANCODE_UP: MoveChoice(-1); return true;
        case SDL_SCANCODE_DOWN: MoveChoice(1); return true;
        case SDL_SCANCODE_PAGEUP: MoveChoice(-page); return true;
        case SDL_SCANCODE_PAGEDOWN: MoveChoice(page); return true;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: Act(0); return true;
        case SDL_SCANCODE_TAB:
            if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LCTRL))
            {
                m_tab_row->SetNextActiveTab(!pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT), true);
                return true;
            }
            break;
        default: break;
        }
    }
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    // The window is not playing (TakesAllInput): every press and hold of the keyboard stays here; a release goes on, so
    // a trigger held as the window opened lets go. The gamepad's own buttons go on to the stage.
    return keyboard_action != WINDOW_KEY_RELEASED && dik < XR_CONTROLLER_BUTTON_INVALID;
}

void CUIDebugMenuWnd::Command(pcstr command) { debug_commands().emplace_back(command); }

void CUIDebugMenuWnd::Run(pcstr command)
{
    const std::string_view all = command;
    const size_t space = all.find(' ');
    const std::string_view verb = all.substr(0, space);
    const size_t rest = space == std::string_view::npos ? space : all.find_first_not_of(' ', space);
    const xr_string given(rest == std::string_view::npos ? std::string_view{} : all.substr(rest));
    const int number = atoi(given.c_str());

    const Tab& tab = *Current();
    if (verb == "tab")
    {
        const auto it = std::ranges::find(m_tabs, given, &Tab::id);
        if (it != m_tabs.end())
            m_tab_row->SetActiveTabByIndex(u32(it - m_tabs.begin()));
    }
    else if (verb == "category")
        SetCategory(std::min(size_t(std::max(number, 0)), tab.categories.size()));
    else if (verb == "search")
    {
        m_search->SetText(given.c_str());
        Refilter(false);
    }
    else if (verb == "pick" && size_t(number) < tab.shown.size())
        Choose(tab.shown[size_t(number)], true);
    else if (verb == "pick_key")
    {
        const auto it =
            std::ranges::find_if(tab.entries, [&given](const Entry& entry) { return entry.row.key == given; });
        if (it != tab.entries.end())
            Choose(size_t(it - tab.entries.begin()), true);
    }
    else if (verb == "count")
        SetCount(number);
    else if (verb == "choice")
        SetSide(number - 1);
    else if (verb == "press")
        Act(given == "second"       ? ui::debug_press::second :
            given == "third"        ? ui::debug_press::third :
            given == "mark"         ? ui::debug_press::mark :
            given.starts_with("quick") ? ui::debug_press::quick + std::clamp(atoi(given.c_str() + 5) - 1, 0, ui::debug_press::quick_most - 1) :
                                      ui::debug_press::primary);

    if (verb == "state" || verb == "press" || verb == "search")
        LogState();
}

void CUIDebugMenuWnd::LogState() const
{
    const Tab& tab = m_tabs[m_tab];
    Msg("* [debug menu] tab %s, category %zu, query '%s', %zu of %zu shown, first '%s', picked '%s', count %d, "
        "choice %d, status '%s'",
        tab.id.c_str(), tab.category, tab.query.c_str(), tab.shown.size(), tab.entries.size(),
        tab.shown.empty() ? "" : internal_name(tab.entries[tab.shown[0]].row).c_str(),
        tab.chosen < tab.entries.size() ? internal_name(tab.entries[tab.chosen].row).c_str() : "", tab.count, tab.choice + 1,
        tab.answer.said.c_str());
}

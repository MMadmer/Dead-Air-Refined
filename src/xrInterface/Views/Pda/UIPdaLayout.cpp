// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIPdaLayout.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Map.h"
#include "xrInterface/Model/Pda.h"
#include "xrInterface/Views/Pda/PdaButton.h"
#include "xrInterface/Views/Pda/UIMap.h"
#include "xrInterface/Views/Pda/UIMapWnd.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Pda/map_spot.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <algorithm>

namespace
{
struct PdaModuleData
{
    u32 words_every, hint_wait;
    float canvas_width, canvas_height, border, border_least, icon, empty_height;
    void Read(const Tuning::Section& in)
    {
        in(words_every, "words_every");
        in(hint_wait, "hint_wait");
        in(canvas_width, "canvas_width", 1.f);
        in(canvas_height, "canvas_height", 1.f);
        in(border, "border");
        in(border_least, "border_least");
        in(icon, "icon");
        in(empty_height, "empty_height");
    }
};
const Tuning::Table<PdaModuleData> g_pda_module{"engine_pda_module"};

struct PdaModuleMapData
{
    float move_step, name_width, name_height, name_size;
    shared_str name_look, name_font, name_colour;
    float card_width, card_height, card_margin;
    shared_str card_look, card_font, card_colour, card_colour_dim;
    Fvector4 words, picture, caption, time, time_left, about; // x, y, width, height
    float words_size, caption_size, time_size, about_size;
    void Read(const Tuning::Section& in)
    {
        in(move_step, "move_step");
        in(name_width, "name_width");
        in(name_height, "name_height");
        in(name_size, "name_size");
        in(name_look, "name_look");
        in(name_font, "name_font");
        in(name_colour, "name_colour");
        in(card_width, "card_width");
        in(card_height, "card_height");
        in(card_margin, "card_margin");
        in(card_look, "card_look");
        in(card_font, "card_font");
        in(card_colour, "card_colour");
        in(card_colour_dim, "card_colour_dim");
        in(words, "words");
        in(words_size, "words_size");
        in(picture, "picture");
        in(caption, "caption");
        in(caption_size, "caption_size");
        in(time, "time");
        in(time_left, "time_left");
        in(time_size, "time_size");
        in(about, "about");
        in(about_size, "about_size");
    }
};
const Tuning::Table<PdaModuleMapData> g_pda_module_map{"engine_pda_module_map"};

CGameFont* font_of(const xr_string& name)
{
    CGameFont* const font = UI().Font().Find(name);
    return font ? font : UI().Font().pFontLetterica18Russian;
}

ETextAlignment h_align(char a)
{
    return a == 'c' ? CGameFont::alCenter : a == 'r' ? CGameFont::alRight : CGameFont::alLeft;
}

EVTextAlignment v_align(char a) { return a == 't' ? valTop : a == 'b' ? valBottom : valCenter; }

// ---- reading the Lua item list ---------------------------------------------------
using luabind::object;

bool lua_type_is(const object& o, int t) { return luabind::type(o) == t; }

xr_string get_str(const object& t, pcstr key)
{
    const object v = t[key];
    return lua_type_is(v, LUA_TSTRING) ? xr_string(luabind::object_cast<pcstr>(v)) : xr_string();
}

float get_num(const object& t, pcstr key, float def)
{
    const object v = t[key];
    return lua_type_is(v, LUA_TNUMBER) ? luabind::object_cast<float>(v) : def;
}

bool get_color(const object& t, pcstr key, u32& out)
{
    const object v = t[key];
    if (!lua_type_is(v, LUA_TNUMBER))
        return false;
    const double d = luabind::object_cast<double>(v);
    out = d <= 0.0 ? 0u : d >= 4294967295.0 ? 0xFFFFFFFFu : u32(d);
    return true;
}

void get_list(const object& t, pcstr key, xr_vector<xr_string>& out)
{
    out.clear();
    const object v = t[key];
    if (!lua_type_is(v, LUA_TTABLE))
        return;
    for (int i = 1;; ++i)
    {
        const object s = v[i];
        if (!lua_type_is(s, LUA_TSTRING))
            break;
        out.emplace_back(luabind::object_cast<pcstr>(s));
    }
}

bool starts_with(const xr_string& s, pcstr prefix, xr_string* rest = nullptr)
{
    const size_t n = xr_strlen(prefix);
    if (s.size() < n || 0 != s.compare(0, n, prefix))
        return false;
    if (rest)
        *rest = s.substr(n);
    return true;
}
} // namespace

// ================================================================================ items

CUIPdaItem::CUIPdaItem(CUIPdaLayout& owner, const CUIPdaLayout::SItem& item)
    : CUIWindow("CUIPdaItem"), m_owner(owner), m_item(item)
{
    if (Clickable())
        UI().Focus().RegisterFocusable(this);
}

CUIPdaItem::~CUIPdaItem() { UI().Focus().UnregisterFocusable(this); }

bool CUIPdaItem::Clickable() const
{
    return m_item.kind == "row" || (m_item.kind == "button" && !m_item.action.empty());
}

void CUIPdaItem::InitParts()
{
    // The parts are placed in canvas units and scaled per axis like everything else of the
    // layout: a square icon stays square in 16:9, where the virtual width is stretched.
    const float scale = m_owner.Scale();
    const Fvector2 k = m_owner.Scale2();
    const Fvector2 size = GetWndSize();
    const float W = size.x / k.x, H = size.y / k.y;
    const auto rect = [&](float x1, float y1, float x2, float y2) { return Frect().set(x1 * k.x, y1 * k.y, x2 * k.x, y2 * k.y); };
    const bool button = m_item.kind == "button";

    if (m_item.look.size())
    {
        if (const SUIShapeSkin* const look = UITheme::Skin(m_item.look.c_str()))
            SetShapeSkin(std::make_unique<SUIShapeSkin>(*look));
        else
            Msg("! XMS PDA: there is no look [%s]", m_item.look.c_str());
    }

    if (m_item.kind == "image" && !m_item.texture.empty())
    {
        m_image = xr_new<CUIStatic>("pda_image");
        m_image->SetAutoDelete(true);
        AttachChild(m_image);
        m_image->SetWndRect(Frect().set(0.f, 0.f, size.x, size.y));
        m_image->InitTexture(m_item.texture.c_str(), false);
        m_image->SetStretchTexture(m_item.stretch);
        m_image->SetTextureColor(m_item.tint);
        if (m_item.radius > 0.f)
            m_image->SetTextureRounding(UI().ClientToScreenScaledY(m_item.radius * scale));
    }

    const PdaButton::Place parts = button ?
        PdaButton::place({W, H, m_item.icon_size, !m_item.icon.empty(), m_item.has_text, m_item.align, m_item.valign}) :
        PdaButton::Place{.caption = {0.f, 0.f, W, H}};
    const auto part = [&](const PdaButton::Box& box) { return rect(box.left, box.top, box.right, box.bottom); };
    if (button && !m_item.icon.empty())
    {
        m_image = xr_new<CUIStatic>("pda_icon");
        m_image->SetAutoDelete(true);
        AttachChild(m_image);
        m_image->SetWndRect(part(parts.icon));
        m_image->InitTexture(m_item.icon.c_str(), false);
        m_image->SetStretchTexture(true);
        m_image->SetTextureColor(m_item.icon_color);
    }

    if (m_item.kind == "text" || (button && m_item.has_text))
    {
        m_label = xr_new<CUIStatic>("pda_label");
        m_label->SetAutoDelete(true);
        AttachChild(m_label);
        m_label->SetWndRect(part(parts.caption));
        m_label->TextureOff();
        m_label->SetFont(font_of(m_item.font));
        m_label->SetTextColor(m_item.text_color);
        m_label->SetTextAlignment(h_align(m_item.align));
        m_label->SetVTextAlignment(parts.stacked ? valTop : v_align(m_item.valign));
        m_label->SetTextComplexMode(m_item.wrap);
        m_label->SetEllipsis(!m_item.wrap);
    }

    if (m_item.kind == "list")
    {
        m_rows = xr_new<CUIScrollView>();
        m_rows->SetAutoDelete(true);
        AttachChild(m_rows);
        m_rows->SetWndRect(Frect().set(0.f, 0.f, size.x, size.y));
        m_rows->InitScrollView();
        if (!m_item.empty.empty())
        {
            m_empty = xr_new<CUIStatic>("pda_list_empty");
            m_empty->SetAutoDelete(true);
            AttachChild(m_empty);
            m_empty->SetWndRect(rect(0.f, 0.f, W, _min(H, g_pda_module->empty_height)));
            m_empty->TextureOff();
            m_empty->SetFont(font_of(m_item.font));
            m_empty->SetTextColor(m_item.text_color);
            m_empty->SetTextAlignment(CGameFont::alCenter);
            m_empty->SetVTextAlignment(valCenter);
            m_empty->SetText(m_item.empty.c_str());
            m_empty->Show(false);
        }
    }
    Restyle();
}

void CUIPdaItem::SetLabel(pcstr text)
{
    if (m_label)
        m_label->SetText(text);
}

void CUIPdaItem::SetEmptyShown(bool v)
{
    if (m_empty)
        m_empty->Show(v);
}

Frect CUIPdaItem::Card() const
{
    Frect card;
    GetAbsoluteRect(card);
    if (m_item.kind == "row")
        card.rb.y = card.lt.y + m_item.row_h * m_owner.Scale();
    return card;
}

void CUIPdaItem::SetRowSelected(const bool v)
{
    m_row_selected = v;
    Restyle();
}

void CUIPdaItem::Restyle()
{
    const bool over = Clickable() && CursorOverWindow();
    const bool pressed = over && m_pressed;
    const bool selected = m_item.kind == "row" ? m_row_selected : m_owner.IsSelected(this);

    const SUIShapeSkin::Look look = pressed ? SUIShapeSkin::Pushed :
        selected                            ? SUIShapeSkin::Checked :
        over                                ? SUIShapeSkin::Highlight :
                                              SUIShapeSkin::Normal;
    Change(m_look, u8(look));
    Change(m_back,
        pressed && m_item.has_press            ? m_item.press :
            selected && m_item.has_selected ? m_item.selected :
            over && m_item.has_hover        ? m_item.hover :
                                              m_item.color);
    const SUIShapeSkin* const skin = GetShapeSkin();
    Change(m_framed, over && !skin && pInput->IsCurrentInputTypeController());

    if (m_item.kind != "button")
        return;
    if (m_label)
        m_label->SetTextColor(selected && m_item.has_text_selected ? m_item.text_selected :
                over && m_item.has_text_hover                      ? m_item.text_hover :
                !m_item.has_text_color && skin && skin->HasText(look) ? skin->text[look] :
                                                                     m_item.text_color);
    if (m_image)
        m_image->SetTextureColor(selected && m_item.has_icon_selected ? m_item.icon_selected : m_item.icon_color);
}

void CUIPdaItem::Draw()
{
    const bool shaped = m_item.kind != "text" && m_item.kind != "image";
    const float scale = m_owner.Scale();
    SUIShapeStyle shape;
    shape.radius = m_item.radius * scale;

    DrawShapeSkin();
    // The fill lies under the children, the outline over them: a frame stays a frame.
    if (shaped && color_get_A(m_back))
    {
        shape.fill = m_back;
        UIShape::Draw(Card(), shape);
    }
    inherited::Draw();
    if (shaped && m_item.has_border)
    {
        shape.fill = 0;
        shape.line = m_item.border;
        shape.border = std::max(m_item.border_w, g_pda_module->border_least) * scale;
        UIShape::Draw(Card(), shape);
    }
    if (m_framed)
        if (const SUIShapeSkin* const frame = UITheme::Skin("focus"))
            UIShape::Draw(Card(), frame->looks[SUIShapeSkin::Normal]);
}

void CUIPdaItem::Update()
{
    inherited::Update();

    if (m_item.hint.empty())
        return;
    if (CursorOverWindow() && g_btnHint->Vacant() &&
        Device.dwTimeContinual > FocusReceiveTime() + g_pda_module->hint_wait)
        g_btnHint->ShowFor(this, m_item.hint.c_str());
    if (g_btnHint->Owner() == this)
        g_btnHint->Draw_();
}

void CUIPdaItem::OnFocusReceive()
{
    inherited::OnFocusReceive();
    StayAwake(!m_item.hint.empty());
    Restyle();
}

void CUIPdaItem::OnFocusLost()
{
    inherited::OnFocusLost();
    StayAwake(false);
    m_pressed = false;
    Restyle();
    if (g_btnHint->Owner() == this)
        g_btnHint->Discard();
}

void CUIPdaItem::Show(bool status)
{
    inherited::Show(status);
    if (!status && g_btnHint->Owner() == this)
        g_btnHint->Discard();
}

bool CUIPdaItem::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    // children first: a button inside a group or a row gets its own click
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    const bool click = mouse_action == WINDOW_LBUTTON_DOWN || mouse_action == WINDOW_LBUTTON_UP ||
        mouse_action == WINDOW_LBUTTON_DB_CLICK || mouse_action == WINDOW_RBUTTON_DOWN;
    if (!Clickable())
        return click && (m_item.kind == "rect" || m_item.kind == "group") && color_get_A(m_item.color) > 0;
    if (m_item.kind == "row" && y > m_item.row_h * m_owner.Scale())
        return false;

    switch (mouse_action)
    {
    case WINDOW_LBUTTON_DOWN:
    case WINDOW_LBUTTON_DB_CLICK:
        m_pressed = true;
        Restyle();
        return true;
    case WINDOW_LBUTTON_UP:
        if (m_pressed)
        {
            m_pressed = false;
            Restyle();
            m_owner.OnItemClick(this);
        }
        return true;
    default: break;
    }
    return false;
}

// ================================================================================ layout

CUIPdaLayout::CUIPdaLayout(CUIPdaWnd& pda)
    : m_pda(pda), m_canvas{g_pda_module->canvas_width, g_pda_module->canvas_height}
{
}

CUIPdaLayout::~CUIPdaLayout()
{
    if (m_host)
        ui::pda().page_lives(nullptr);
    if (g_btnHint && g_btnHint->Owner())
        g_btnHint->Discard();
    for (CUIWindow* w : {m_under, m_over})
    {
        if (!w)
            continue;
        if (CUIWindow* parent = w->GetParent())
            parent->DetachChild(w);
        xr_delete(w);
    }
}

bool CUIPdaLayout::ReadItems(const object& list, xr_vector<SItem>& out, xr_string& err)
{
    out.clear();
    if (!lua_type_is(list, LUA_TTABLE))
    {
        err = "no item list";
        return false;
    }
    for (int i = 1;; ++i)
    {
        const object t = list[i];
        if (lua_type_is(t, LUA_TNIL))
            break;
        if (!lua_type_is(t, LUA_TTABLE))
        {
            err = "an item is not a table";
            return false;
        }
        SItem it;
        it.kind = get_str(t, "kind");
        const xr_string layer = get_str(t, "layer");
        it.layer = layer == "page" ? lrPage : layer == "overlay" ? lrOverlay : lrChrome;
        it.page = get_str(t, "page");
        it.parent = int(get_num(t, "parent", 0.f));
        it.id = get_str(t, "id");
        const float x = get_num(t, "x", 0.f), y = get_num(t, "y", 0.f);
        it.rect.set(x, y, x + get_num(t, "w", 0.f), y + get_num(t, "h", 0.f));
        {
            const object v = t["visible"];
            it.visible = !lua_type_is(v, LUA_TBOOLEAN) || luabind::object_cast<bool>(v);
        }
        it.look = get_str(t, "look").c_str();
        get_color(t, "color", it.color);
        it.has_hover = get_color(t, "hover", it.hover);
        it.has_press = get_color(t, "press", it.press);
        it.has_selected = get_color(t, "selected", it.selected);
        it.has_border = get_color(t, "border", it.border);
        get_color(t, "tint", it.tint);
        it.radius = get_num(t, "radius", 0.f);
        it.border_w = get_num(t, "border_w", g_pda_module->border);
        it.texture = get_str(t, "texture");
        {
            const object v = t["stretch"];
            it.stretch = !lua_type_is(v, LUA_TBOOLEAN) || luabind::object_cast<bool>(v);
        }
        {
            const object v = t["text"];
            it.has_text = lua_type_is(v, LUA_TSTRING);
            if (it.has_text)
                it.text = luabind::object_cast<pcstr>(v);
        }
        it.font = get_str(t, "font");
        it.hint = get_str(t, "hint");
        it.has_text_color = get_color(t, "text_color", it.text_color);
        it.has_text_hover = get_color(t, "text_hover", it.text_hover);
        it.has_text_selected = get_color(t, "text_selected", it.text_selected);
        const xr_string align = get_str(t, "align"), valign = get_str(t, "valign");
        it.align = align.empty() ? 'l' : align[0];
        it.valign = valign.empty() ? 'c' : valign[0];
        {
            const object v = t["wrap"];
            it.wrap = lua_type_is(v, LUA_TBOOLEAN) && luabind::object_cast<bool>(v);
        }
        it.icon = get_str(t, "icon");
        it.icon_size = get_num(t, "icon_size", g_pda_module->icon);
        get_color(t, "icon_color", it.icon_color);
        it.has_icon_selected = get_color(t, "icon_selected", it.icon_selected);
        get_list(t, "action", it.action);
        get_list(t, "selected_on", it.selected_on);
        it.row_h = get_num(t, "row_h", 0.f);
        it.gap = get_num(t, "gap", 0.f);
        it.empty = get_str(t, "empty");
        it.row = int(get_num(t, "row", 0.f));
        it.zoom = get_str(t, "zoom");
        if (it.parent < 0 || it.parent >= i)
        {
            err = "an item names a parent after itself";
            return false;
        }
        out.emplace_back(std::move(it));
    }
    return true;
}

void CUIPdaLayout::Scaled(const Frect& canvas, Frect& out) const
{
    out.set(canvas.lt.x * m_scale.x, canvas.lt.y * m_scale.y, canvas.rb.x * m_scale.x, canvas.rb.y * m_scale.y);
}

bool CUIPdaLayout::Read(const ui::PdaPageFile& file)
{
    luabind::functor<object> build;
    if (!GEnv.ScriptEngine->functor("xms_pda.build", build))
    {
        Msg("! XMS PDA: xms_pda.build is missing - the stock PDA stays");
        return false;
    }
    object result;
    try
    {
        result = build(file.module.c_str(), file.path.c_str());
    }
    catch (...)
    {
        Msg("! XMS PDA: [%s] %s: the layout script failed - the stock PDA stays", file.module.c_str(), file.path.c_str());
        return false;
    }
    if (!lua_type_is(result, LUA_TTABLE))
        return false; // xms_pda.build logged why

    xr_string err;
    if (!ReadItems(result["items"], m_read, err))
    {
        Msg("! XMS PDA: [%s] %s: %s - the stock PDA stays", file.module.c_str(), file.path.c_str(), err.c_str());
        return false;
    }

    m_module = file.module.c_str();
    m_tab = get_str(result, "tab").c_str();
    ui::pda().dress_marks(get_str(result, "spot_patch").c_str(), file.module);
    m_id = get_str(result, "id");
    m_title = get_str(result, "title");
    {
        const object c = result["canvas"];
        if (lua_type_is(c, LUA_TTABLE))
            m_canvas.set(_max(get_num(c, "w", g_pda_module->canvas_width), 1.f),
                _max(get_num(c, "h", g_pda_module->canvas_height), 1.f));
    }
    {
        const object d = result["device"];
        if (lua_type_is(d, LUA_TTABLE))
        {
            const object n = d["noise"], c = d["close"];
            m_noise = !lua_type_is(n, LUA_TBOOLEAN) || luabind::object_cast<bool>(n);
            m_close = !lua_type_is(c, LUA_TBOOLEAN) || luabind::object_cast<bool>(c);
        }
    }
    m_start = get_str(result, "start");
    {
        const object k = result["keys"];
        if (lua_type_is(k, LUA_TTABLE))
        {
            m_key_map = get_str(k, "map");
            m_key_tasks = get_str(k, "tasks");
            m_key_contacts = get_str(k, "contacts");
        }
    }

    {
        const object v = result["vars"];
        if (lua_type_is(v, LUA_TTABLE))
            for (luabind::iterator it(v), end; it != end; ++it)
                if (lua_type_is(it.key(), LUA_TSTRING) && lua_type_is(*it, LUA_TSTRING))
                    m_defaults[luabind::object_cast<pcstr>(it.key())] = luabind::object_cast<pcstr>(*it);
    }

    const object pages = result["pages"];
    for (int i = 1; lua_type_is(pages, LUA_TTABLE); ++i)
    {
        const object p = pages[i];
        if (!lua_type_is(p, LUA_TTABLE))
            break;
        m_pages.push_back({.id = get_str(p, "id"), .title = get_str(p, "title"), .stock = get_str(p, "stock")});
    }
    // Beside the game's own pages it begins with a page of its own: one of the game's would lead back to its tab.
    if (m_tab.size())
    {
        const auto own = [](const SPage& page) { return page.stock.empty(); };
        const auto start = std::ranges::find(m_pages, m_start, &SPage::id);
        if (start == m_pages.end() || !own(*start))
        {
            const auto first = std::ranges::find_if(m_pages, own);
            m_start = first != m_pages.end() ? first->id : xr_string();
        }
    }
    return true;
}

void CUIPdaLayout::Build(CUIWindow& host, const Frect& screen)
{
    m_host = &host;
    m_scale.set(screen.width() / m_canvas.x, screen.height() / m_canvas.y);

    m_under = xr_new<CUIWindow>("xms_pda_under");
    m_under->SetAutoDelete(false);
    m_under->SetWndRect(screen);
    host.AttachChild(m_under);

    m_chrome = xr_new<CUIWindow>("xms_pda_chrome");
    m_chrome->SetAutoDelete(true);
    m_chrome->SetWndRect(Frect().set(0.f, 0.f, screen.width(), screen.height()));
    m_under->AttachChild(m_chrome);

    for (SPage& page : m_pages)
    {
        page.root = xr_new<CUIWindow>("xms_pda_page");
        page.root->SetAutoDelete(true);
        page.root->SetWndRect(Frect().set(0.f, 0.f, screen.width(), screen.height()));
        page.root->Show(false);
        m_under->AttachChild(page.root);
    }

    m_over = xr_new<CUIWindow>("xms_pda_overlay");
    m_over->SetAutoDelete(false);
    m_over->SetWndRect(screen);
    host.AttachChild(m_over);

    CreateItems(m_read, nullptr);
    m_read = {};
    ui::pda().page_lives(this);
    RefreshTexts(true);

    Msg("* XMS PDA: layout [%s] of module [%s]: %u page(s), %u item(s)", m_id.c_str(), m_module.c_str(),
        u32(m_pages.size()), u32(m_items.size()));
}

// Creates windows for items whose parent indices point into the same list. `list_parent`
// is the list the items are rows of (null for a whole layout).
void CUIPdaLayout::CreateItems(const xr_vector<SItem>& items, CUIWindow* list_parent)
{
    xr_vector<CUIWindow*> windows(items.size(), nullptr);
    for (size_t i = 0; i < items.size(); ++i)
    {
        const SItem& it = items[i];
        CUIWindow* parent = nullptr;
        if (it.parent > 0)
            parent = windows[it.parent - 1];
        else if (list_parent)
            parent = list_parent;
        else if (it.layer == lrOverlay)
            parent = m_over;
        else if (it.layer == lrPage)
        {
            for (const SPage& p : m_pages)
                if (p.id == it.page)
                    parent = p.root;
        }
        else
            parent = m_chrome;
        if (!parent)
            continue; // the parent could not be made; neither can its children

        if (it.kind == "map")
        {
            CUIPdaItem* frame = CreateItem(it, parent);
            windows[i] = frame;
            if (!m_map)
            {
                m_map = CreateMap(frame);
                m_map_page = it.page;
                m_map_global = it.zoom == "global";
            }
            continue;
        }
        // the rows of a list live in its scroll view, one after another
        CUIPdaItem* list = smart_cast<CUIPdaItem*>(parent);
        if (it.kind == "row" && list && list->Rows())
        {
            CUIPdaItem* row = xr_new<CUIPdaItem>(*this, it);
            row->Item().row_h = it.rect.height();
            Frect r;
            Scaled(Frect().set(0.f, 0.f, it.rect.width(), it.rect.height() + list->Item().gap), r);
            row->SetWndRect(r);
            row->InitParts();
            list->Rows()->AddWindow(row, true);
            m_items.push_back(row);
            windows[i] = row;
            continue;
        }
        windows[i] = CreateItem(it, parent);
    }

    // a list shows its "nothing here" line while it has no rows
    for (CUIPdaItem* item : m_items)
        if (item->Rows())
            item->SetEmptyShown(item->Rows()->Empty());
}

CUIPdaItem* CUIPdaLayout::CreateItem(const SItem& item, CUIWindow* parent)
{
    CUIPdaItem* w = xr_new<CUIPdaItem>(*this, item);
    w->SetAutoDelete(true);
    Frect r;
    Scaled(item.rect, r);
    w->SetWndRect(r);
    parent->AttachChild(w);
    w->InitParts();
    if (!item.visible)
        w->Show(false);
    m_items.push_back(w);
    if (item.has_text && strchr(item.text.c_str(), '{'))
        m_dynamic.push_back(w);
    else if (item.has_text)
        w->SetLabel(item.text.c_str());
    return w;
}

CUIMapWnd* CUIPdaLayout::CreateMap(CUIWindow* parent)
{
    const Fvector2 size = parent->GetWndSize();
    // The card of a mark and the names of the levels are those of the game's own map (pda_tasks.xml).
    // Widths are of a screen of 4:3.
    const PdaModuleMapData& look = *g_pda_module_map;
    const float kx = UI().get_current_kx();
    string1024 part;
    xr_sprintf(part,
        "<w><map_wnd scroll_enable=\"0\" map_move_step=\"%g\">"
        "<main_wnd x=\"0\" y=\"0\" width=\"%.1f\" height=\"%.1f\"/>"
        "<level_frame x=\"0\" y=\"0\" width=\"%.1f\" height=\"%.1f\"/>"
        "<level_name x=\"0\" y=\"0\" width=\"%.1f\" height=\"%g\" shape=\"%s\">"
        "<text font=\"%s\" font_size=\"%g\" align=\"c\" vert_align=\"c\" color=\"%s\"/></level_name>"
        "<map_hint_item x=\"0\" y=\"0\" width=\"%.1f\" height=\"%g\" margin=\"%g\" shape=\"%s\">",
        look.move_step, size.x, size.y, size.x, size.y, look.name_width * kx, look.name_height, look.name_look.c_str(),
        look.name_font.c_str(), look.name_size, look.name_colour.c_str(), look.card_width * kx, look.card_height,
        look.card_margin, look.card_look.c_str());
    xr_string text = part;
    const auto add_words = [&](const pcstr node, const Fvector4& at, const float font_size, const shared_str& colour,
                               const pcstr laid) {
        xr_sprintf(part,
            "<%s x=\"%.1f\" y=\"%g\" width=\"%.1f\" height=\"%g\">"
            "<text font=\"%s\" font_size=\"%g\" %s color=\"%s\"/></%s>",
            node, at.x * kx, at.y, at.z * kx, at.w, look.card_font.c_str(), font_size, laid, colour.c_str(), node);
        text += part;
    };
    constexpr pcstr in_lines = "complex_mode=\"1\"", in_middle = "vert_align=\"c\"";
    add_words("simple_text", look.words, look.words_size, look.card_colour, in_lines);
    xr_sprintf(part, "<t_icon x=\"%.1f\" y=\"%g\" width=\"%.1f\" height=\"%g\" stretch=\"1\"/>", look.picture.x * kx,
        look.picture.y, look.picture.z * kx, look.picture.w);
    text += part;
    add_words("t_caption", look.caption, look.caption_size, look.card_colour, in_lines);
    add_words("t_time", look.time, look.time_size, look.card_colour_dim, in_middle);
    add_words("t_time_rem", look.time_left, look.time_size, look.card_colour_dim, in_middle);
    add_words("t_hint_text", look.about, look.about_size, look.card_colour, in_lines);
    text += "</map_hint_item></map_wnd></w>";

    CUIXml xml;
    if (!xml.Set(text.c_str(), false))
    {
        Msg("! XMS PDA: the map slot could not be described");
        return nullptr;
    }
    CUIMapWnd* map = xr_new<CUIMapWnd>();
    if (!map->InitFromXml(xml, "map_wnd", false))
    {
        xr_delete(map);
        Msg("! XMS PDA: the map could not be made");
        return nullptr;
    }
    map->SetAutoDelete(true);
    parent->AttachChild(map);
    // not CUIMapWnd::Show: that one centres on the player, and the PDA is built before there is one
    map->CUIWindow::Show(false);
    return map;
}

CUIPdaItem* CUIPdaLayout::FindItem(pcstr id) const
{
    if (!id || !id[0])
        return nullptr;
    for (CUIPdaItem* item : m_items)
        if (item->Item().id == id)
            return item;
    return nullptr;
}

void CUIPdaLayout::Forget(CUIWindow* w)
{
    // a list's rows are going away: drop every window under `w` from the registries
    const auto under = [w](CUIWindow* item) {
        for (CUIWindow* p = item; p; p = p->GetParent())
            if (p == w)
                return true;
        return false;
    };
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), under), m_items.end());
    m_dynamic.erase(std::remove_if(m_dynamic.begin(), m_dynamic.end(), under), m_dynamic.end());
}

// ---- pages ----------------------------------------------------------------------

void CUIPdaLayout::ApplyPage()
{
    const SPage* current = nullptr;
    for (const SPage& p : m_pages)
    {
        const bool on = p.id == m_page;
        p.root->Show(on && p.stock.empty());
        if (on)
            current = &p;
    }
    ShowMap(m_shown && m_page == m_map_page && m_stock.empty());
    if (current && !current->stock.empty())
        ShowStock(current->stock.c_str());
    else if (!m_stock.empty())
        HideStock();
    m_under->Show(m_stock.empty());
    RefreshTexts(true);
    for (CUIPdaItem* item : m_items)
        item->Restyle();
}

bool CUIPdaLayout::Page(pcstr id)
{
    for (const SPage& p : m_pages)
    {
        if (p.id != id)
            continue;
        if (m_page != id)
            m_prev_page = m_page;
        m_page = id;
        if (m_shown)
            ApplyPage();
        return true;
    }
    return false;
}

void CUIPdaLayout::ShowStock(pcstr section)
{
    // Beside the game's own pages there is a tab for it.
    if (m_tab.size())
    {
        // The next time its own page opens.
        m_page = m_prev_page.empty() ? m_start : m_prev_page;
        if (m_shown)
            m_pda.OpenTab(section);
        return;
    }
    m_stock = section;
    if (!m_shown)
        return;
    ShowMap(false);
    m_pda.ShowStockSection(section);
    m_under->Show(false);
    RaiseOverlay();
}

void CUIPdaLayout::HideStock()
{
    m_stock.clear();
    m_pda.HideStockSection();
    m_under->Show(true);
}

void CUIPdaLayout::RaiseOverlay()
{
    // the stock section was attached after the layout; the overlay goes back on top
    if (m_host && m_over && m_host->IsChild(m_over))
    {
        m_host->DetachChild(m_over);
        m_host->AttachChild(m_over);
    }
}

void CUIPdaLayout::StockAction(pcstr section)
{
    // a stock page of the layout that shows this section is that page
    for (const SPage& p : m_pages)
        if (p.stock == section)
        {
            Page(p.id.c_str());
            return;
        }
    if (m_page.size())
        m_prev_page = m_page;
    ShowStock(section);
}

void CUIPdaLayout::OpenStock(pcstr section)
{
    if (0 == xr_strcmp(section, "eptTasks") || 0 == xr_strcmp(section, "eptMap"))
        OpenKey("map");
    else if (0 == xr_strcmp(section, "eptContacts"))
        OpenKey("contacts");
    else
        StockAction(section);
}

void CUIPdaLayout::OpenKey(pcstr key)
{
    const xr_string& action = 0 == xr_strcmp(key, "map") ? m_key_map :
        0 == xr_strcmp(key, "contacts")                   ? m_key_contacts :
                                                            m_key_tasks;
    if (!action.empty())
        RunAction(action, nullptr);
}

void CUIPdaLayout::OnShow()
{
    m_shown = true;
    if (m_page.empty())
        m_page = m_start;
    // a stock section opened by an action outside any page is not reopened
    if (!m_stock.empty())
    {
        bool page_stock = false;
        for (const SPage& p : m_pages)
            page_stock |= p.id == m_page && p.stock == m_stock;
        if (!page_stock)
            m_stock.clear();
    }
    ApplyPage();
}

void CUIPdaLayout::OnHide()
{
    m_shown = false;
    ShowMap(false);
    if (g_btnHint->Owner())
        g_btnHint->Discard();
}

void CUIPdaLayout::ShowMap(bool on)
{
    // CUIMapWnd::Show centres on the player: once per change, and never without one
    if (!m_map || on == m_map->IsShown())
        return;
    if (on)
    {
        ui::map().Refresh();
        if (!ui::map().player->level.size())
            return;
    }
    m_map->Show(on);
    // the first time only: afterwards the player's own zoom and scroll stay
    if (on && !m_map_opened)
    {
        m_map_opened = true;
        if (m_map_global)
            m_map->ViewGlobalMap();
    }
}

bool CUIPdaLayout::ShowsMap() const { return m_map && m_map->IsShown(); }

void CUIPdaLayout::DrawHint()
{
    if (ShowsMap())
        m_map->DrawHint();
}

// ---- state ------------------------------------------------------------------------

bool CUIPdaLayout::IsSelected(const CUIPdaItem* item) const
{
    const auto& on = item->Item().selected_on;
    return std::find(on.begin(), on.end(), m_page) != on.end();
}

bool CUIPdaLayout::ShowItem(pcstr id, int mode)
{
    CUIPdaItem* item = FindItem(id);
    if (!item)
        return false;
    const bool show = mode < 0 ? !item->IsShown() : mode > 0;
    item->Show(show);
    if (item->Item().kind == "map")
        ShowMap(show && m_shown && m_page == m_map_page && m_stock.empty());
    return true;
}

bool CUIPdaLayout::SetText(pcstr id, pcstr text)
{
    CUIPdaItem* item = FindItem(id);
    if (!item || (item->Item().kind != "text" && item->Item().kind != "button"))
        return false;
    item->Item().text = text ? text : "";
    item->Item().has_text = true;
    const bool dynamic = strchr(item->Item().text.c_str(), '{') != nullptr;
    const auto it = std::find(m_dynamic.begin(), m_dynamic.end(), item);
    if (dynamic && it == m_dynamic.end())
        m_dynamic.push_back(item);
    else if (!dynamic && it != m_dynamic.end())
        m_dynamic.erase(it);
    xr_string shown;
    Format(item->Item().text.c_str(), shown);
    item->SetLabel(shown.c_str());
    return true;
}

bool CUIPdaLayout::SetRows(pcstr id, const object& items)
{
    CUIPdaItem* list = FindItem(id);
    if (!list || !list->Rows())
        return false;
    xr_vector<SItem> rows;
    xr_string err;
    if (!ReadItems(items, rows, err))
    {
        Msg("! XMS PDA: rows of [%s]: %s", id, err.c_str());
        return false;
    }
    // the old rows leave the registries before the scroll view deletes them
    for (CUIWindow* row : list->Rows()->Items())
        Forget(row);
    list->Rows()->Clear();
    CreateItems(rows, list);
    RefreshTexts(true);
    return true;
}

void CUIPdaLayout::Format(pcstr raw, xr_string& out) const
{
    out.clear();
    if (!raw)
        return;
    for (pcstr p = raw; *p;)
    {
        pcstr close = *p == '{' ? strchr(p, '}') : nullptr;
        if (!close)
        {
            out += *p++;
            continue;
        }
        const xr_string name(p + 1, close);
        xr_string value;
        bool known = true;
        if (name == "title")
            value = m_title;
        else if (name == "page")
        {
            for (const SPage& pg : m_pages)
                if (pg.id == m_page)
                    value = pg.title;
        }
        else if (const auto word = ui::pda().word(name))
            value = word->c_str() ? word->c_str() : "";
        else
            known = DefaultVar(name.c_str(), value);
        if (known)
            out += value;
        else
            out.append(p, close + 1);
        p = close + 1;
    }
}

bool CUIPdaLayout::DefaultVar(pcstr name, xr_string& out) const
{
    const auto it = name ? m_defaults.find(name) : m_defaults.end();
    if (it == m_defaults.end())
        return false;
    out = it->second;
    return true;
}

void CUIPdaLayout::RefreshTexts(bool force)
{
    if (!force && Device.dwTimeGlobal < m_next_format)
        return;
    m_next_format = Device.dwTimeGlobal + g_pda_module->words_every;
    xr_string shown;
    for (CUIPdaItem* item : m_dynamic)
    {
        if (!force && !item->IsShown())
            continue;
        Format(item->Item().text.c_str(), shown);
        item->SetLabel(shown.c_str());
    }
}

void CUIPdaLayout::Update() { RefreshTexts(false); }

// ---- actions ----------------------------------------------------------------------

void CUIPdaLayout::OnItemClick(CUIPdaItem* item)
{
    // a row is the list's selection from now on
    if (item->Item().kind == "row")
    {
        if (CUIWindow* pad = item->GetParent())
            for (CUIWindow* w : pad->GetChildWndList())
                if (CUIPdaItem* row = smart_cast<CUIPdaItem*>(w))
                    row->SetRowSelected(row == item);
    }
    // copied: an action may rebuild the list the item lives in
    const xr_vector<xr_string> actions = item->Item().action;
    for (const xr_string& a : actions)
        RunAction(a, item);
}

bool CUIPdaLayout::Click(pcstr id, int row)
{
    CUIPdaItem* item = FindItem(id);
    if (!item)
        return false;
    if (row <= 0)
    {
        OnItemClick(item);
        return true;
    }
    if (!item->Rows())
        return false;
    for (CUIWindow* w : item->Rows()->Items())
        if (CUIPdaItem* r = smart_cast<CUIPdaItem*>(w); r && r->Item().row == row)
        {
            OnItemClick(r);
            return true;
        }
    return false;
}

void CUIPdaLayout::RunAction(const xr_string& action, CUIPdaItem* item)
{
    xr_string arg;
    if (starts_with(action, "page:", &arg))
        Page(arg.c_str());
    else if (action == "back")
    {
        if (!m_stock.empty() && (m_prev_page.empty() || m_prev_page == m_page))
        {
            HideStock();
            ApplyPage();
        }
        else if (!m_prev_page.empty())
            Page(m_prev_page.c_str());
    }
    else if (action == "close")
        m_pda.HideDialog();
    else if (starts_with(action, "show:", &arg))
        ShowItem(arg.c_str(), 1);
    else if (starts_with(action, "hide:", &arg))
        ShowItem(arg.c_str(), 0);
    else if (starts_with(action, "toggle:", &arg))
        ShowItem(arg.c_str(), -1);
    else if (starts_with(action, "stock:", &arg))
        StockAction(arg.c_str());
    else if (starts_with(action, "map:", &arg))
    {
        if (!m_map)
            return;
        if (m_page != m_map_page)
            Page(m_map_page.c_str());
        if (arg == "actor")
            m_map->ViewActor();
        else if (arg == "zoom_in")
            m_map->ViewZoomIn();
        else if (arg == "zoom_out")
            m_map->ViewZoomOut();
        else if (arg == "global")
            m_map->ViewGlobalMap();
    }
    else if (starts_with(action, "var:", &arg))
    {
        const size_t eq = arg.find('=');
        if (eq != xr_string::npos)
        {
            xr_string value;
            Format(arg.substr(eq + 1).c_str(), value);
            ui::pda().keep_word(arg.substr(0, eq), value);
            RefreshTexts(true);
        }
    }
    else // signal: and lua: belong to the scripts
        ui::pda().page_act(action, item ? item->Item().id : xr_string{}, item ? item->Item().row : 0);
}

void CUIPdaLayout::Describe(xr_string& out) const
{
    string512 line;
    xr_sprintf(line, "layout %s (module %s), page %s%s%s, map %s\n", m_id.c_str(), m_module.c_str(), m_page.c_str(),
        m_stock.empty() ? "" : ", stock ", m_stock.c_str(), m_map ? (m_map->IsShown() ? "shown" : "hidden") : "none");
    out += line;
    for (const SPage& p : m_pages)
    {
        xr_sprintf(line, "page %s%s%s %s\n", p.id.c_str(), p.stock.empty() ? "" : " stock=", p.stock.c_str(),
            p.root->IsShown() ? "shown" : "hidden");
        out += line;
    }
    for (const CUIPdaItem* item : m_items)
    {
        const SItem& it = item->Item();
        if (it.id.empty() && it.kind != "row")
            continue;
        Frect abs;
        item->GetAbsoluteRect(abs);
        bool visible = item->IsShown();
        for (const CUIWindow* p = item->GetParent(); p && visible; p = p->GetParent())
            visible = p->IsShown();
        string32 row;
        row[0] = 0;
        if (it.kind == "row")
            xr_sprintf(row, "#%d", it.row);
        xr_sprintf(line, "item %s %s%s %s %.0f,%.0f,%.0f,%.0f\n", it.kind.c_str(), it.id.c_str(), row,
            visible ? "visible" : "hidden", abs.lt.x, abs.lt.y, abs.width(), abs.height());
        out += line;
    }

    // What the map slot shows: a mark has a window on the map of its level only while the slot holds it; a pointer is the
    // arrow to one outside.
    if (!ShowsMap())
        return;
    const ui::Map& map = ui::map();
    const auto found = m_map->GameMaps().find(map.player->level);
    if (found == m_map->GameMaps().end() || !found->second->IsShown())
        return;
    for (CUIWindow* child : found->second->GetChildWndList())
    {
        const CMapSpot* const spot = smart_cast<const CMapSpot*>(child);
        const ui::MarkView* const mark = spot ? map.marks.Find(spot->Mark()) : nullptr;
        if (!mark || !spot->IsShown() || spot->Role() == MapSpotRole::Border)
            continue;
        Frect abs;
        spot->GetAbsoluteRect(abs);
        Fvector2 center;
        abs.getcenter(center);
        const auto card = map.card(mark->id);
        const shared_str words = card ? card->OfTask() ? card->name : card->words : shared_str{};
        xr_sprintf(line, "spot %u %s %.0f,%.0f %s\n", mark->object,
            spot->Role() == MapSpotRole::Pointer ? "pointer" : "shown", center.x, center.y,
            words.size() ? words.c_str() : "");
        out += line;
    }
}

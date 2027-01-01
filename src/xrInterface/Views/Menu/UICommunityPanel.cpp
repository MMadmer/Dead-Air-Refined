// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UICommunityPanel.h"

#include "xrCore/Platform/Program.h"
#include "xrCore/Tuning.h"
#include "xrCore/Threading/OwnThread.h"
#include "xrEngine/da_media.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/CommunityHtmlCanvas.h"
#include "xrServices/RemoteConfig.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"

int g_dar_community_links = 1;

namespace
{
// configs\engine\menu_lines.ltx
struct MenuLinks
{
    float page_height, focus_margin;

    void Read(const Tuning::Section& in)
    {
        in(page_height, "page_height", 1.f);
        in(focus_margin, "focus_margin");
    }
};
const Tuning::Table<MenuLinks> g_menu_links{"engine_menu_links"};

// the address of the link `element` is in, empty when none
xr_string link_of(litehtml::element::ptr element)
{
    for (; element; element = element->parent())
    {
        const char* tag = element->get_tagName();
        if (tag && !xr_stricmp(tag, "a"))
        {
            const char* href = element->get_attr("href");
            return href ? href : "";
        }
    }
    return {};
}

// Everything of `element` that is drawn: what lies in a link may reach out of it.
void reach(const litehtml::element& element, litehtml::position& all)
{
    const litehtml::position own = element.get_placement();
    if (own.width > 0 && own.height > 0)
    {
        if (all.width <= 0)
            all = own;
        else
        {
            const float right = std::max(all.right(), own.right()), bottom = std::max(all.bottom(), own.bottom());
            all.x = std::min(all.x, own.x);
            all.y = std::min(all.y, own.y);
            all.width = right - all.x;
            all.height = bottom - all.y;
        }
    }
    for (const auto& child : element.children())
        reach(*child, all);
}

// The browser, for https:// only: the page cannot run a program or open a file.
void open_in_browser(const xr_string& url)
{
    if (url.compare(0, 8, "https://") || url.find_first_of(" \"<>\\^`{|}") != xr_string::npos)
    {
        Msg("! [community] a link that is not an https:// address is not opened: %s", url.c_str());
        return;
    }
    Msg("* [community] opening %s", url.c_str());
    // the shell may take a while to start a browser: not on the frame
    Threading::OwnThread("Browser", [address = std::string(url.c_str())] { Platform::open_address(address); }).detach();
}
} // namespace

// A link of the page: the button of the mouse and of the gamepad goes down and up on it.
class CUICommunityPanel::Link final : public CUIWindow
{
public:
    Link(Impl& page) : CUIWindow("Community link"), m_page(page)
    {
        if (const SUIShapeSkin* frame = UITheme::Skin("focus"))
            SetShapeSkin(std::make_unique<SUIShapeSkin>(*frame));
        UI().Focus().RegisterFocusable(this);
    }
    ~Link() override { UI().Focus().UnregisterFocusable(this); }

    void SetFramed(bool framed) { Change(m_framed, framed); }
    void Draw() override
    {
        if (m_framed)
            CUIWindow::Draw();
    }
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;

    pcstr GetDebugType() override { return "Community link"; }

private:
    Impl& m_page;
    bool m_framed{};
};

struct CUICommunityPanel::Impl
{
    std::unique_ptr<CommunityHtmlCanvas> canvas;
    litehtml::document::ptr doc;
    u32 revision{ u32(-1) };

    // the screen the page was laid out for, and its scale: screen pixels to a CSS pixel
    u32 screen_w{}, screen_h{};
    float scale{ 1.f };
    float page_w{};

    bool dirty{ true };
    bool moved{}; // the links lie elsewhere now
    Irect pixels{}; // where the picture lies on the screen
    xr_string id; // its name for da_media, a new one for a new size
    u32 serial{};
    CUIStaticItem item;
    bool shown{};
    bool behind{}; // another window lies over the menu

    Fvector2 cursor{ -1.f, -1.f }; // CSS pixels
    bool over{};
    xr_string pressed; // the link the left button went down on

    ~Impl() { drop_picture(); }

    void drop_picture()
    {
        if (id.empty())
            return;
        item.GetShader()->destroy();
        da_media_forget(id.c_str());
        id.clear();
        shown = false;
    }

    // the page's viewport for this screen; litehtml reads it once, so a page made before it sees it again
    void viewport()
    {
        screen_w = Device.dwWidth;
        screen_h = Device.dwHeight;
        scale = float(screen_h) / g_menu_links->page_height;
        page_w = float(screen_w) / scale;
        canvas->SetViewport(page_w, g_menu_links->page_height, scale);
    }

    void layout()
    {
        viewport();
        doc->media_changed();
        doc->render(page_w);
        dirty = moved = true;
    }

    // the page anew when RemoteConfig has another; nothing when it has none
    void take_page()
    {
        if (RemoteConfig::Revision(RemoteConfig::Document::Menu) == revision)
            return;
        u32 now = 0;
        const xr_string text = RemoteConfig::Text(RemoteConfig::Document::Menu, &now);
        revision = now;
        doc.reset();
        moved = true;
        drop_picture();
        pressed.clear();
        over = false;
        cursor.set(-1.f, -1.f); // what the resting cursor is over is asked anew
        if (text.empty())
            return;
        if (!canvas)
            canvas = std::make_unique<CommunityHtmlCanvas>();
        if (!canvas->Valid())
            return;
        viewport();
        doc = litehtml::document::createFromString(litehtml::estring(text.c_str()), canvas.get());
        if (!doc)
        {
            Msg("! [community] the page does not parse");
            return;
        }
        doc->render(page_w);
        dirty = true;
    }

    void hover(const Fvector2& at)
    {
        if (at.similar(cursor, EPS_L))
            return;
        cursor = at;
        litehtml::position::vector boxes;
        if (doc->on_mouse_over(at.x, at.y, at.x, at.y, boxes))
        {
            doc->render(page_w);
            dirty = true;
        }
        over = !link_of(std::const_pointer_cast<litehtml::element>(doc->get_over_element())).empty();
    }

    void paint()
    {
        dirty = false;
        // what is drawn, within the screen
        litehtml::position area = canvas->Measure(doc);
        const float left = std::max(area.x, 0.f), top = std::max(area.y, 0.f);
        const float right = std::min(area.right(), page_w), bottom = std::min(area.bottom(), g_menu_links->page_height);
        area = litehtml::position(left, top, right - left, bottom - top);
        if (area.width <= 0 || area.height <= 0)
        {
            drop_picture();
            return;
        }
        // whole screen pixels round what is drawn
        const Irect px{{iFloor(area.x * scale), iFloor(area.y * scale)},
            {iCeil(area.right() * scale), iCeil(area.bottom() * scale)}};
        const u32 w = u32(px.width()), h = u32(px.height());
        const litehtml::position snapped(px.lt.x / scale, px.lt.y / scale, w / scale, h / scale);
        xr_vector<u8> rgba;
        if (!canvas->Rasterize(doc, snapped, w, h, rgba))
        {
            drop_picture();
            return;
        }

        string64 name;
        xr_sprintf(name, "community_%u_%ux%u", serial, w, h);
        if (id != name)
        {
            drop_picture();
            ++serial;
            xr_sprintf(name, "community_%u_%ux%u", serial, w, h);
            id = name;
            da_media_publish(id.c_str(), w, h, rgba.data());
            item.CreateShader((xr_string(DA_MEDIA_PICTURE) + id).c_str(), "hud" DELIMITER "default");
        }
        else
            da_media_publish(id.c_str(), w, h, rgba.data());
        pixels = px;
        shown = true;
    }

    void leave()
    {
        litehtml::position::vector boxes;
        if (doc->on_mouse_leave(boxes))
        {
            doc->render(page_w);
            dirty = true;
        }
        cursor.set(-1.f, -1.f);
        over = false;
        pressed.clear();
    }

    [[nodiscard]] xr_string under_cursor() const
    {
        return link_of(std::const_pointer_cast<litehtml::element>(doc->get_over_element()));
    }

    void press()
    {
        if (!doc || !over)
            return;
        litehtml::position::vector boxes;
        if (doc->on_lbutton_down(cursor.x, cursor.y, cursor.x, cursor.y, boxes))
        {
            doc->render(page_w);
            dirty = true;
        }
        pressed = under_cursor();
    }

    // Opens the link the button went down and up on, anywhere on it.
    void release()
    {
        if (!doc || pressed.empty())
            return;
        litehtml::position::vector boxes;
        if (doc->on_lbutton_up(cursor.x, cursor.y, cursor.x, cursor.y, boxes))
        {
            doc->render(page_w);
            dirty = true;
        }
        if (under_cursor() == pressed)
            open_in_browser(pressed);
        pressed.clear();
    }
};

bool CUICommunityPanel::Link::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_DOWN)
        m_page.press();
    else if (mouse_action == WINDOW_LBUTTON_UP)
        m_page.release();
    else
        return CUIWindow::OnMouseAction(x, y, mouse_action);
    return true;
}

CUICommunityPanel::CUICommunityPanel() : CUIWindow(CUICommunityPanel::GetDebugType()), m(std::make_unique<Impl>())
{
    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
    StayAwake(true);
}

CUICommunityPanel::~CUICommunityPanel() = default;

void CUICommunityPanel::PlaceLinks()
{
    for (Link* link : m_links)
        DetachChild(link);
    m_links.clear();
    if (!m->doc)
        return;

    Fvector2 unit;
    UI().ClientToScreenScaled(unit, 1.f, 1.f);
    const Fvector2 css{m->scale / unit.x, m->scale / unit.y};
    for (const auto& element : m->doc->root()->select_all("a"))
    {
        litehtml::position box;
        reach(*element, box);
        if (link_of(element).empty() || box.width <= 0)
            continue;
        auto* link = xr_new<Link>(*m);
        link->SetAutoDelete(true);
        AttachChild(link);
        const float margin = g_menu_links->focus_margin;
        link->SetWndPos({(box.x - margin) * css.x, (box.y - margin) * css.y});
        link->SetWndSize({(box.width + 2 * margin) * css.x, (box.height + 2 * margin) * css.y});
        m_links.push_back(link);
    }
}

const CUICommunityPanel::Link* CUICommunityPanel::Focused() const
{
    const auto it = std::ranges::find(m_links, UI().Focus().GetFocused());
    return it != m_links.end() ? *it : nullptr;
}

void CUICommunityPanel::Update()
{
    CUIWindow::Update();

    m->take_page();
    if (m->doc && (m->screen_w != Device.dwWidth || m->screen_h != Device.dwHeight))
        m->layout();
    if (std::exchange(m->moved, false))
    {
        PlaceLinks();
        Stale();
    }
    if (!m->doc)
        return;

    // Behind another window the page is not shown, and nothing of it is hovered: its place is that of the window's hints.
    auto* dialog = smart_cast<CUIDialogWnd*>(GetTop());
    const bool behind = dialog && dialog->GetHolder() && dialog->GetHolder()->TopInputReceiver() != dialog;
    if (std::exchange(m->behind, behind) != behind)
        Stale();
    if (behind)
    {
        if (m->cursor.x >= 0.f)
            m->leave();
    }
    else
    {
        // The cursor on the page: the interface's units to screen pixels to CSS pixels.
        const Fvector2 cursor = GetUICursor().GetCursorPosition();
        Fvector2 screen;
        UI().ClientToScreenScaled(screen, cursor.x, cursor.y);
        m->hover({screen.x / m->scale, screen.y / m->scale});
        if (!m->over)
            m->pressed.clear();
    }
    const Link* focused = Focused();
    for (Link* link : m_links)
        link->SetFramed(link == focused);

    if (m->dirty)
    {
        m->paint();
        Stale();
    }
}

void CUICommunityPanel::Draw()
{
    if (m->behind)
        return;
    if (m->shown)
    {
        // The picture pixel for pixel: its rectangle of the screen back into the interface's units.
        Fvector2 unit;
        UI().ClientToScreenScaled(unit, 1.f, 1.f);
        m->item.SetTextureRect(Frect().set(0.f, 0.f, float(m->pixels.width()), float(m->pixels.height())));
        m->item.SetPos(m->pixels.lt.x / unit.x, m->pixels.lt.y / unit.y);
        m->item.SetSize(Fvector2{m->pixels.width() / unit.x, m->pixels.height() / unit.y});
        m->item.SetTextureColor(0xFFFFFFFF);
        m->item.Render();
    }
    CUIWindow::Draw();
}

// The arrows go as the steps of the gamepad do; Enter opens what they stand on.
bool CUICommunityPanel::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    const Link* link = Focused();
    if (!link || CPadStage::IsButton(dik) || (keyboard_action != WINDOW_KEY_PRESSED && keyboard_action != WINDOW_KEY_HOLD))
        return CUIWindow::OnKeyboardAction(dik, keyboard_action);

    FocusDirection way;
    switch (GetBindedAction(dik, EKeyContext::UI))
    {
    case kUI_MOVE_LEFT: way = FocusDirection::Left; break;
    case kUI_MOVE_RIGHT: way = FocusDirection::Right; break;
    case kUI_MOVE_UP: way = FocusDirection::Up; break;
    case kUI_MOVE_DOWN: way = FocusDirection::Down; break;
    case kUI_ACCEPT:
        if (keyboard_action == WINDOW_KEY_PRESSED)
        {
            m->press();
            m->release();
        }
        return true;
    default: return CUIWindow::OnKeyboardAction(dik, keyboard_action);
    }
    if (keyboard_action != WINDOW_KEY_PRESSED)
        return true;

    auto& focus = UI().Focus();
    const auto [ahead, aside] = focus.FindClosestFocusable(link->GetAbsoluteCenterPos(), way);
    if (const CUIWindow* to = ahead ? ahead : way == FocusDirection::Down ? focus.First() : aside)
        focus.SetFocused(to);
    return true;
}

// Down from a link is the first line again.
bool CUICommunityPanel::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (controller_action == WINDOW_KEY_PRESSED && state.y > 0.f && IsBinded(kUI_MOVE, axis, EKeyContext::UI) && Focused())
    {
        UI().Focus().SetFocused(UI().Focus().First());
        return true;
    }
    return CUIWindow::OnControllerAction(axis, state, controller_action);
}

#include "pch.hpp"

#include "UIWindow.h"

#include "Cursor/UICursor.h"
#include "Static/UIPadGlyph.h"
#include "Static/UIShape.h"
#include "ui_base.h"
#include "xrEngine/editor_helper.h"

CUIWindow::PPModeHandler CUIWindow::m_ppModeHandler{};
CUIWindow::DestroyHandler CUIWindow::m_destroyHandler{};

CUIWindow::CUIWindow(pcstr window_name) : m_windowName(window_name)
{
    Show(true);
    Enable(true);
}

CUIWindow::~CUIWindow()
{
    if (m_destroyHandler)
        m_destroyHandler(this);
    ResetPPMode();

    // Both directions of the message-target link die with this window: whoever
    // targeted it must not keep the freed pointer (SetCurrentValues on an orphaned
    // tab control virtual-called a destroyed dialog through exactly that).
    SetMessageTarget(nullptr);
    for (CUIWindow* dependent : m_targetedBy)
        dependent->m_pMessageTarget = nullptr;
    m_targetedBy.clear();

    VERIFY(!(GetParent() && IsAutoDelete()));

    CUIWindow* parent = GetParent();
    bool ad = IsAutoDelete();
    if (parent && !ad)
        parent->CUIWindow::DetachChild(this);
    else if (parent)
    {
        // an auto-delete window destroyed past DetachChild left a dangling pointer in
        // the parent's child list, virtual-called on the next Draw. Cannot call
        // DetachChild from here - it would xr_delete(this) re-entrantly.
        auto& siblings = parent->m_ChildWndList;
        const auto it = std::find(siblings.begin(), siblings.end(), this);
        if (it != siblings.end())
        {
            if (parent->m_pMouseCapturer == this)
                parent->SetCapture(this, false);

            siblings.erase(it);
            parent->Rearranged();

            const shared_str self_name = WindowName();
            Msg("~ UI: auto-delete window [%s] destroyed past DetachChild - unlinked from the parent",
                self_name.c_str() ? self_name.c_str() : "unnamed");
        }
        SetParent(nullptr);
    }

    DetachAll();
    if (m_motion)
        GEnv.UIRender->DropMotion(m_motion);
}

void CUIWindow::SetPPModeHandler(PPModeHandler handler)
{
    m_ppModeHandler = handler;
}

void CUIWindow::SetDestroyHandler(DestroyHandler handler) { m_destroyHandler = handler; }

void CUIWindow::SetPPMode()
{
    if (m_bPP)
        return;

    m_bPP = true;
    if (m_ppModeHandler)
        m_ppModeHandler(this, true);
    Show(false);
}

void CUIWindow::ResetPPMode()
{
    if (!m_bPP)
        return;

    if (m_ppModeHandler)
        m_ppModeHandler(this, false);
    m_bPP = false;
}

void CUIWindow::SetShapeSkin(std::unique_ptr<SUIShapeSkin> skin)
{
    m_shapeSkin = std::move(skin);
    Stale();
}

void CUIWindow::SetMotion(const Fvector2& offset, u32 tint)
{
    m_shift = offset;
    Move(tint);
}

void CUIWindow::SetScale(const UISpace& space)
{
    m_space = space;
    Move(m_moved.tint);
}

void CUIWindow::Move(u32 tint)
{
    const float scale = m_space.scale;
    const Fvector2 at = Fvector2(m_shift).mul(scale).mad(m_space.about, 1.f - scale);
    const UIMotion now{{UI().ClientToScreenScaledX(at.x), UI().ClientToScreenScaledY(at.y)}, tint, scale};
    if (now == m_moved)
        return;
    if (!m_motion)
    {
        // What the windows inside had drawn does not move by it.
        m_motion = GEnv.UIRender->MakeMotion();
        m_record = {};
        Stale();
    }
    m_moved = now;
    ++s_motions;
    GEnv.UIRender->SetMotion(m_motion, now);
}

void CUIWindow::Paint()
{
    if (!UICanvas::Recording())
    {
        Draw();
        return;
    }
    if (CUIWindow* painter = UICanvas::Drawing(); painter && m_pParentWnd != painter)
    {
        // Drawn over the heads of the windows between: these count as drawn, so a change reaches the painter. One that lies
        // elsewhere cannot tell its painter of a change, which asks it every frame then.
        CUIWindow* w = m_pParentWnd;
        for (; w && w != painter; w = w->m_pParentWnd)
            w->m_stale = false;
        if (!w)
            UICanvas::Unsure();
    }
    if (!m_stale && UICanvas::Again(m_record, AbsoluteRect()))
        return;

    m_stale = false;
    UICanvas::Turn turn(this, m_record);
    if (m_motion)
        GEnv.UIRender->BeginMotion(m_motion);
    Draw();
    if (m_motion)
        GEnv.UIRender->EndMotion();
}

bool CUIWindow::DrawShapeSkin()
{
    if (!m_shapeSkin)
        return false;
    m_shapeSkinDrawn = true;

    SUIShapeStyle look = m_shapeSkin->looks[std::min<u8>(ShapeLook(), SUIShapeSkin::Count - 1)];
    const u32 tint = ShapeTint();
    if (tint != 0xFFFFFFFF)
    {
        const auto multiply = [tint](u32 color)
        {
            return color_argb(color_get_A(color) * color_get_A(tint) / 255, color_get_R(color) * color_get_R(tint) / 255,
                color_get_G(color) * color_get_G(tint) / 255, color_get_B(color) * color_get_B(tint) / 255);
        };
        look.fill = multiply(look.fill);
        // the ticks that are not lit keep the colour of an empty scale
        if (look.kind != SUIShapeStyle::Kind::Ticks)
            look.line = multiply(look.line);
        look.markColor = multiply(look.markColor);
        look.frame = multiply(look.frame);
    }
    // what is on keeps its look under the cursor and takes the cursor's frame
    if (ShapeLook() == SUIShapeSkin::Checked && m_bCursorOverWindow)
    {
        look.frame = m_shapeSkin->looks[SUIShapeSkin::Highlight].frame;
        look.frameOut = m_shapeSkin->looks[SUIShapeSkin::Highlight].frameOut;
    }
    Frect rect;
    ShapeRect(rect);
    UIShape::Draw(rect, look);
    return true;
}

bool CUIWindow::TakeLookOf(pcstr piece)
{
    if (m_shapeSkin && !m_shapeSkinOfPicture)
        return true;
    if (const SUIShapeSkin* look = UITheme::Picture(piece))
    {
        SetShapeSkin(std::make_unique<SUIShapeSkin>(*look));
        m_shapeSkinOfPicture = true;
    }
    else if (m_shapeSkin)
        SetShapeSkin(nullptr);
    return m_shapeSkin != nullptr;
}

void CUIWindow::Draw()
{
    // a plain window draws its skin here; one that drew it from its own Draw already did
    if (m_shapeSkin && !std::exchange(m_shapeSkinDrawn, false))
    {
        DrawShapeSkin();
        m_shapeSkinDrawn = false;
    }

    for (auto it = m_ChildWndList.begin(); m_ChildWndList.end() != it; ++it)
    {
        if (!(*it)->IsShown())
            continue;
        if ((*it)->GetCustomDraw())
            continue;
        (*it)->Paint();
    }
}

void CUIWindow::Draw(float x, float y)
{
    SetWndPos(Fvector2().set(x, y));
    Draw();
}

void CUIWindow::Update()
{
    const u32 cursor = UI().CursorStamp();
    const bool look = std::exchange(m_cursor_seen, cursor) != cursor;
    if (look)
    {
        // RECEIVE and LOST focus
        const bool over = GetUICursor().IsVisible() && AbsoluteRect().in(GetUICursor().GetCursorPosition());
        if (m_bCursorOverWindow != over)
        {
            if (over)
                OnFocusReceive();
            else
                OnFocusLost();
        }
    }
    else if (!m_awake)
        return;

    // By index, re-read every step: a child's update may attach or detach windows of this list (a script window
    // closing itself at the end of the game), and an iterator kept across that read freed memory.
    for (size_t i = 0; i < m_ChildWndList.size(); ++i)
    {
        CUIWindow* child = m_ChildWndList[i];
        if (child->IsShown() && (look || child->m_awake))
            child->Update();
    }
}

void CUIWindow::AttachChild(CUIWindow* pChild)
{
    R_ASSERT(pChild);
    if (!pChild)
        return;

    R_ASSERT(!IsChild(pChild));
    pChild->SetParent(this);
    m_ChildWndList.push_back(pChild);
    Rearranged();
}

void CUIWindow::DetachChild(CUIWindow* pChild)
{
    R_ASSERT(pChild);
    if (!pChild)
        return;

    if (m_pMouseCapturer == pChild)
        SetCapture(pChild, false);
    if (m_pKeyboardCapturer == pChild)
        SetKeyboardCapture(pChild, false);

    //.	SafeRemoveChild			(pChild);
    auto it = std::find(m_ChildWndList.begin(), m_ChildWndList.end(), pChild);
    if (it == m_ChildWndList.end())
    {
        // live R_ASSERT was a guaranteed player-facing fatal on a mismatched detach
        const shared_str child_name = pChild->WindowName();
        const shared_str self_name = WindowName();
        Msg("! UI: window [%s] detached from [%s], but the child list does not have it - skipped",
            child_name.c_str() ? child_name.c_str() : "unnamed",
            self_name.c_str() ? self_name.c_str() : "unnamed");
        return;
    }
    m_ChildWndList.erase(it);
    Rearranged();

    pChild->SetParent(nullptr);

    if (pChild->IsAutoDelete())
        xr_delete(pChild);
}

void CUIWindow::DetachAll()
{
    while (!m_ChildWndList.empty())
    {
        DetachChild(m_ChildWndList.back());
    }
}

const Frect& CUIWindow::AbsoluteRect() const
{
    if (m_absolute_layout == s_layout)
        return m_absolute;

    GetWndRect(m_absolute);
    if (const CUIWindow* parent = GetParent())
    {
        const Frect& around = parent->AbsoluteRect();
        const float left = around.lt.x + m_absolute.lt.x, top = around.lt.y + m_absolute.lt.y;
        m_absolute.set(left, top, left + GetWidth(), top + GetHeight());
    }
    m_absolute_layout = s_layout;
    return m_absolute;
}

//реакция на мышь
//координаты курсора всегда, кроме начального вызова
//задаются относительно текущего окна

#define DOUBLE_CLICK_TIME 250

bool CUIWindow::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    cursor_pos.x = x;
    cursor_pos.y = y;

    if (WINDOW_LBUTTON_DOWN == mouse_action)
    {
        static u32 _last_db_click_frame = 0;
        const u32 dwCurTime = Device.dwTimeContinual;

        if ((_last_db_click_frame != Device.dwFrame) && (dwCurTime - m_dwLastClickTime < DOUBLE_CLICK_TIME))
        {
            mouse_action = WINDOW_LBUTTON_DB_CLICK;
            _last_db_click_frame = Device.dwFrame;
        }

        m_dwLastClickTime = dwCurTime;
    }

    if (!GetParent())
    {
        const Frect& wndRect = GetWndRect();
        // What holds the mouse, an open list or a dragged slider, has it past the edge of the window too.
        if (!m_pMouseCapturer && !wndRect.in(cursor_pos))
            return false;
        //получить координаты относительно окна
        cursor_pos.x -= wndRect.lt.x;
        cursor_pos.y -= wndRect.lt.y;
    }

    //если есть дочернее окно,захватившее мышь, то
    //сообщение направляем ему сразу
    if (m_pMouseCapturer)
    {
        m_pMouseCapturer->OnMouseAction(cursor_pos.x - m_pMouseCapturer->GetWndRect().lt.x,
            cursor_pos.y - m_pMouseCapturer->GetWndRect().lt.y, mouse_action);
        return true;
    }

    // handle any action
    switch (mouse_action)
    {
    case WINDOW_MOUSE_MOVE: OnMouseMove(); break;
    case WINDOW_MOUSE_WHEEL_DOWN: OnMouseScroll(WINDOW_MOUSE_WHEEL_DOWN); break;
    case WINDOW_MOUSE_WHEEL_UP: OnMouseScroll(WINDOW_MOUSE_WHEEL_UP); break;
    case WINDOW_MOUSE_WHEEL_LEFT: OnMouseScroll(WINDOW_MOUSE_WHEEL_LEFT); break;
    case WINDOW_MOUSE_WHEEL_RIGHT: OnMouseScroll(WINDOW_MOUSE_WHEEL_RIGHT); break;
    case WINDOW_LBUTTON_DOWN:
        if (OnMouseDown(MOUSE_1))
            return true;
        break;
    case WINDOW_RBUTTON_DOWN:
        if (OnMouseDown(MOUSE_2))
            return true;
        break;
    case WINDOW_CBUTTON_DOWN:
        if (OnMouseDown(MOUSE_3))
            return true;
        break;
    case WINDOW_LBUTTON_DB_CLICK:
        if (OnDbClick())
            return true;
        break;
    default: break;
    }

    //Проверка на попадание мыши в окно,
    //происходит в обратном порядке, чем рисование окон
    //(последние в списке имеют высший приоритет)
    WINDOW_LIST::reverse_iterator it = m_ChildWndList.rbegin();

    for (; it != m_ChildWndList.rend(); ++it)
    {
        CUIWindow* w = (*it);
        const Frect& wndRect = w->GetWndRect();
        if (wndRect.in(cursor_pos))
        {
            if (w->IsEnabled())
            {
                if (w->OnMouseAction(
                        cursor_pos.x - w->GetWndRect().lt.x, cursor_pos.y - w->GetWndRect().lt.y, mouse_action))
                    return true;
            }
        }
        else if (w->IsEnabled() && w->CursorOverWindow())
        {
            if (w->OnMouseAction(cursor_pos.x - w->GetWndRect().lt.x, cursor_pos.y - w->GetWndRect().lt.y, mouse_action))
                return true;
        }
    }

    return false;
}

bool CUIWindow::ScrollAt(const Fvector2& at, const float by)
{
    Fvector2 inside = at;
    if (!GetParent())
    {
        if (!m_pMouseCapturer && !GetWndRect().in(at))
            return false;
        inside.sub(GetWndRect().lt);
    }
    const auto within = [&inside](const CUIWindow& window) { return Fvector2(inside).sub(window.GetWndRect().lt); };
    if (m_pMouseCapturer)
        return m_pMouseCapturer->ScrollAt(within(*m_pMouseCapturer), by);
    for (auto it = m_ChildWndList.rbegin(); it != m_ChildWndList.rend(); ++it)
    {
        CUIWindow& window = **it;
        if (window.IsEnabled() && (window.GetWndRect().in(inside) || window.CursorOverWindow()) &&
            window.ScrollAt(within(window), by))
        {
            return true;
        }
    }
    return false;
}

void CUIWindow::OnMouseMove() {}
void CUIWindow::OnMouseScroll(float iDirection) {}
bool CUIWindow::OnDbClick()
{
    if (GetMessageTarget())
        GetMessageTarget()->SendMessage(this, WINDOW_LBUTTON_DB_CLICK);
    return false;
}

bool CUIWindow::OnMouseDown(int mouse_btn) { return false; }
void CUIWindow::OnMouseUp(int mouse_btn) {}
void CUIWindow::OnFocusReceive()
{
    // Real time: a dialog over the paused game (the options from the pause menu) sees no game time pass.
    m_dwFocusReceiveTime = Device.dwTimeContinual;
    m_bCursorOverWindow = true;
    StayAwake(true, awCursor);
    Stale();

    if (GetMessageTarget())
        GetMessageTarget()->SendMessage(this, WINDOW_FOCUS_RECEIVED, nullptr);
}

void CUIWindow::OnFocusLost()
{
    m_dwFocusReceiveTime = 0;
    m_bCursorOverWindow = false;
    StayAwake(false, awCursor);
    Stale();

    if (GetMessageTarget())
        GetMessageTarget()->SendMessage(this, WINDOW_FOCUS_LOST, nullptr);
}

//Сообщение, посылаемое дочерним окном,
//о том, что окно хочет захватить мышь,
//все сообщения от нее будут направляться только
//ему в независимости от того где мышь
void CUIWindow::SetCapture(CUIWindow* pChildWindow, bool capture_status)
{
    if (GetParent())
    {
        GetParent()->SetCapture(this, capture_status);
    }

    if (capture_status)
    {
        //оповестить дочернее окно о потере фокуса мыши
        if (m_pMouseCapturer)
            m_pMouseCapturer->SendMessage(this, WINDOW_MOUSE_CAPTURE_LOST);

        m_pMouseCapturer = pChildWindow;
    }
    else
    {
        m_pMouseCapturer = nullptr;
    }
}

//реакция на клавиатуру
bool CUIWindow::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    bool result;

    //если есть дочернее окно,захватившее клавиатуру, то
    //сообщение направляем ему сразу
    if (m_pKeyboardCapturer)
    {
        result = m_pKeyboardCapturer->OnKeyboardAction(dik, keyboard_action);

        if (result)
            return true;
    }

    WINDOW_LIST::reverse_iterator it = m_ChildWndList.rbegin();

    for (; it != m_ChildWndList.rend(); ++it)
    {
        if ((*it)->IsEnabled())
        {
            result = (*it)->OnKeyboardAction(dik, keyboard_action);

            if (result)
                return true;
        }
    }
    return false;
}

//реакция на геймпад
bool CUIWindow::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    bool result;

    //если есть дочернее окно,захватившее клавиатуру, то
    //сообщение направляем ему сразу
    // XXX: introduce m_pControllerCapturer?
    if (m_pKeyboardCapturer)
    {
        result = m_pKeyboardCapturer->OnControllerAction(axis, state, controller_action);

        if (result)
            return true;
    }

    WINDOW_LIST::reverse_iterator it = m_ChildWndList.rbegin();

    for (; it != m_ChildWndList.rend(); ++it)
    {
        if ((*it)->IsEnabled())
        {
            result = (*it)->OnControllerAction(axis, state, controller_action);

            if (result)
                return true;
        }
    }
    return false;
}

bool CUIWindow::TakesWheel() const
{
    if (pInput && pInput->IsCurrentInputTypeController())
        return false;
    const CUIWindow* over = GetParent();
    while (over && !over->Scrolls())
        over = over->GetParent();
    return !over;
}

bool CUIWindow::OnTextInput(pcstr text)
{
    bool result;

    // если есть дочернее окно,захватившее клавиатуру,
    // то сообщение направляем сразу ему
    if (m_pKeyboardCapturer)
    {
        result = m_pKeyboardCapturer->OnTextInput(text);

        if (result)
            return true;
    }

    WINDOW_LIST::reverse_iterator it = m_ChildWndList.rbegin();

    for (; it != m_ChildWndList.rend(); ++it)
    {
        if ((*it)->IsEnabled())
        {
            result = (*it)->OnTextInput(text);

            if (result)
                return true;
        }
    }
    return false;
}

void CUIWindow::SetKeyboardCapture(CUIWindow* pChildWindow, bool capture_status)
{
    if (GetParent())
        GetParent()->SetKeyboardCapture(this, capture_status);

    if (capture_status)
    {
        if (m_pKeyboardCapturer != pChildWindow)
        {
            //оповестить дочернее окно о потере фокуса клавиатуры
            if (m_pKeyboardCapturer)
                m_pKeyboardCapturer->SendMessage(this, WINDOW_KEYBOARD_CAPTURE_LOST);

            m_pKeyboardCapturer = pChildWindow;
        }
    }
    else
        m_pKeyboardCapturer = nullptr;
}

//обработка сообщений
void CUIWindow::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    //оповестить дочерние окна
    for (auto it = m_ChildWndList.begin(); m_ChildWndList.end() != it; ++it)
    {
        if ((*it)->IsEnabled())
            (*it)->SendMessage(pWnd, msg, pData);
    }
}

//для перевода окна и потомков в исходное состояние
void CUIWindow::Reset()
{
    m_pMouseCapturer    = nullptr;
    m_pKeyboardCapturer = nullptr;
}

void CUIWindow::ResetAll()
{
    for (auto it = m_ChildWndList.begin(); m_ChildWndList.end() != it; ++it)
    {
        (*it)->Reset();
    }
}

CUIWindow* CUIWindow::GetMessageTarget() { return m_pMessageTarget ? m_pMessageTarget : GetParent(); }

void CUIWindow::SetMessageTarget(CUIWindow* pWindow)
{
    if (m_pMessageTarget == pWindow)
        return;

    if (m_pMessageTarget)
    {
        auto& dependents = m_pMessageTarget->m_targetedBy;
        const auto it = std::find(dependents.begin(), dependents.end(), this);
        if (it != dependents.end())
            dependents.erase(it);
    }

    m_pMessageTarget = pWindow;

    if (pWindow)
        pWindow->m_targetedBy.push_back(this);
}

bool CUIWindow::IsChild(CUIWindow* pPossibleChild) const
{
    WINDOW_LIST::const_iterator it = std::find(m_ChildWndList.begin(), m_ChildWndList.end(), pPossibleChild);
    return it != m_ChildWndList.end();
}

CUIWindow* CUIWindow::FindChild(const shared_str name)
{
    if (WindowName() == name)
        return this;

    WINDOW_LIST::const_iterator it = m_ChildWndList.begin();
    WINDOW_LIST::const_iterator it_e = m_ChildWndList.end();
    for (; it != it_e; ++it)
    {
        CUIWindow* pRes = (*it)->FindChild(name);
        if (pRes)
            return pRes;
    }
    return nullptr;
}

void CUIWindow::SetParent(CUIWindow* pNewParent)
{
    R_ASSERT(!(m_pParentWnd && m_pParentWnd->IsChild(this)));

    if (m_pParentWnd && m_awake)
        m_pParentWnd->Wake(-1);
    m_pParentWnd = pNewParent;
    if (m_pParentWnd && m_awake)
        m_pParentWnd->Wake(1);
    ++s_layout;
}

void CUIWindow::ShowChildren(bool show)
{
    for (auto it = m_ChildWndList.begin(); m_ChildWndList.end() != it; ++it)
        (*it)->Show(show);
}

static bool is_in(Frect const& a, Frect const& b) // b in a
{
    return (a.lt.x < b.lt.x) && (a.rb.x > b.rb.x) && (a.lt.y < b.lt.y) && (a.rb.y > b.rb.y);
}

// With a gamepad the cursor stands in the middle of what is chosen, and a hint at the cursor would cover the thing it
// tells of: it takes the first side that has room for it.
static bool stand_beside_chosen(CUIWindow& hint, Frect const& room, float gap, float shift)
{
    const CUIWindow* chosen = UIPadGlyph::InUse() ? UI().Focus().GetFocused() : nullptr;
    if (!chosen)
        return false;
    Frect thing;
    chosen->GetAbsoluteRect(thing);
    thing.sub(shift, 0.f);
    const float width = hint.GetWidth(), height = hint.GetHeight();
    if (width > room.width() || height > room.height())
        return false;

    const float x = std::clamp(thing.lt.x, room.lt.x, room.rb.x - width);
    const float y = std::clamp(thing.lt.y, room.lt.y, room.rb.y - height);
    if (thing.rb.x + gap + width <= room.rb.x)
        hint.SetWndPos({thing.rb.x + gap, y});
    else if (thing.lt.x - gap - width >= room.lt.x)
        hint.SetWndPos({thing.lt.x - gap - width, y});
    else if (thing.rb.y + gap + height <= room.rb.y)
        hint.SetWndPos({x, thing.rb.y + gap});
    else if (thing.lt.y - gap - height >= room.lt.y)
        hint.SetWndPos({x, thing.lt.y - gap - height});
    else
        return false;
    return true;
}

bool fit_in_rect(CUIWindow* w, Frect const& vis_rect, float border, float dx16pos) // this = hint wnd
{
    float const cursor_height = 43.0f;
    Fvector2 cursor_pos = GetUICursor().GetCursorPosition();
    if (UI().is_widescreen())
    {
        cursor_pos.x -= dx16pos;
    }

    if (!vis_rect.in(cursor_pos))
    {
        return false;
    }
    if (stand_beside_chosen(*w, vis_rect, border, UI().is_widescreen() ? dx16pos : 0.f))
        return true;

    Frect rect;
    rect.set(-border, -border, w->GetWidth() - 2.0f * border, w->GetHeight() - 2.0f * border);
    rect.add(cursor_pos.x, cursor_pos.y);

    rect.sub(0.0f, rect.height() - border);
    if (!is_in(vis_rect, rect))
    {
        rect.sub(rect.width() - border, 0.0f);
    }
    if (!is_in(vis_rect, rect))
    {
        rect.add(0.0f, rect.height() - border);
    }
    if (!is_in(vis_rect, rect))
    {
        rect.add(rect.width() - border, cursor_height);
    }

    float yn = rect.lt.y - vis_rect.height() + rect.height() - border + cursor_height;
    if (!is_in(vis_rect, rect))
    {
        rect.sub(0.0f, yn);
    }
    if (!is_in(vis_rect, rect))
    {
        rect.sub(rect.width() - border, 0.0f);
    }

    w->SetWndPos(rect.lt);
    return true;
}

bool CUIWindow::FillDebugTree(const CUIDebugState& debugState)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;
    if (m_ChildWndList.empty())
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_Bullet;

    const bool open = ImGui::TreeNodeEx(this, flags, "%s (%s)", WindowName().c_str(), GetDebugType());

    const bool examined = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    if (examined)
        debugState.examined = this;
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (debugState.settings.drawWndRects && (IsShown() || examined))
    {
        const auto& focus = UI().Focus();
        auto& colors = debugState.settings.colors;

        Frect rect;
        GetAbsoluteRect(rect);
        UI().ClientToScreenScaled(rect.lt, rect.lt.x, rect.lt.y);
        UI().ClientToScreenScaled(rect.rb, rect.rb.x, rect.rb.y);

        Fcolor color;
        const bool hovered = CursorOverWindow();

        if (examined)
            color = colors.examined;
        else if (focus.GetFocused() == this)
            color = colors.focused;
        else if (debugState.settings.coloredRects)
        {
            const u32 alpha = hovered ? 255 : 200;
            // This is pseudo RNG, so when we are seeding it with 'this' pointer
            // we can expect predictable and stable values (no *blinking* at all)
            LegacyRandom rnd;
            rnd.seed((s32)(intptr_t)this);
            color = color_rgba(rnd.randI(255), rnd.randI(255), rnd.randI(255), alpha);
        }
        else if (focus.IsValuable(this))
            color = hovered ? colors.focusableValuableHovered : colors.focusableValuable;
        else if (focus.IsNonValuable(this))
            color = hovered ? colors.focusableNonValuableHovered : colors.focusableNonValuable;
        else
            color = hovered ? colors.normalHovered : colors.normal;

        const auto mainVP = ImGui::GetMainViewport();
        const auto draw_list = examined ? ImGui::GetForegroundDrawList(mainVP) : ImGui::GetBackgroundDrawList(mainVP);
        draw_list->AddRect((const ImVec2&)rect.lt, (const ImVec2&)rect.rb, color.get_windows());
    }

    if (open)
    {
        for (const auto& child : m_ChildWndList)
        {
            child->FillDebugTree(debugState);
        }
        if (!m_ChildWndList.empty())
            ImGui::TreePop();
    }

    return open;
}

void CUIWindow::FillDebugInfo()
{
    if (!ImGui::CollapsingHeader(CUIWindow::GetDebugType()))
        return;

    Fvector2 pos = m_wndPos, size = m_wndSize;
    ImGui::DragFloat2("Position", (float*)&pos);
    ImGui::DragFloat2("Size", (float*)&size);
    Place(pos, size);

    bool v = m_bShowMe;
    if (ImGui::Checkbox("Visible", &v))
        SetVisible(v);

    v = m_bIsEnabled;
    if (ImGui::Checkbox("Enabled", &v))
        m_bIsEnabled = v;

    ImGui::Separator();
    ImGui::BeginDisabled();

    v = m_bAutoDelete;
    if (ImGui::Checkbox("Auto delete", &v))
        m_bAutoDelete = v;

    v = m_bCursorOverWindow;
    if (ImGui::Checkbox("Cursor over window", &v))
        m_bCursorOverWindow = v;

    v = m_bCustomDraw;
    if (ImGui::Checkbox("Custom draw", &v))
        v = m_bCustomDraw;

    ImGui::DragFloat2("Last cursor position", (float*)&cursor_pos);
    ImGui::DragScalar("Last click time", ImGuiDataType_U32, &m_dwLastClickTime);
    ImGui::DragScalar("Focus receive time", ImGuiDataType_U32, &m_dwFocusReceiveTime);
    ImGui::EndDisabled();

    ImGui::Separator();
    ImGui::LabelText("Parent", "%s", m_pParentWnd ? m_pParentWnd->WindowName().c_str() : "none");
    ImGui::LabelText("Mouse capturer", "%s", m_pMouseCapturer ? m_pMouseCapturer->WindowName().c_str() : "none");
    ImGui::LabelText("Keyboard capturer", "%s", m_pKeyboardCapturer ? m_pKeyboardCapturer->WindowName().c_str() : "none");
    ImGui::LabelText("Message target", "%s", m_pMessageTarget ? m_pMessageTarget->WindowName().c_str() : "none");
}

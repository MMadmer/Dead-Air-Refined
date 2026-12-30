#pragma once

#define ui_list xr_vector

//////////////////////////////////////////////////////////////////////////

#include "xrUICore/UIMessages.h"
#include "xrUICore/uiabstract.h"
#include "xrUICore/ui_debug.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/Paint/UICanvas.h"

#include "xrScriptEngine/ScriptExporter.hpp"

#include <memory>

struct SUIShapeSkin;

class CUIWindow : public CUIDebuggable
{
public:
    using PPModeHandler = void (*)(CUIWindow*, bool);
    using DestroyHandler = void (*)(CUIWindow*);

    CUIWindow(pcstr window_name);
    ~CUIWindow() override;

    static void SetPPModeHandler(PPModeHandler handler);
    // Called from every window's destructor: the game's dialog holders keep raw pointers to the windows they draw.
    static void SetDestroyHandler(DestroyHandler handler);
    void SetPPMode();
    void ResetPPMode();
    bool GetPPMode() const { return m_bPP; }

    virtual void SetWndPos(const Fvector2& pos)
    {
        Place(pos, m_wndSize);
    }
    [[nodiscard]]
    const Fvector2& GetWndPos() const
    {
        return m_wndPos;
    }

    [[nodiscard]]
    Fvector2 GetWndCenterPos() const
    {
        return { m_wndPos.x + m_wndSize.x / 2.0f, m_wndPos.y + m_wndSize.y / 2.0f, };
    }

    virtual void SetWndSize(const Fvector2& size)
    {
        Place(m_wndPos, size);
    }
    [[nodiscard]]
    const Fvector2& GetWndSize() const
    {
        return m_wndSize;
    }

    virtual void SetWndRect(const Frect& rect)
    {
        Fvector2 size;
        rect.getsize(size);
        Place(rect.lt, size);
    }

    virtual void SetHeight(float height)
    {
        Place(m_wndPos, { m_wndSize.x, height });
    }
    [[nodiscard]]
    float GetHeight() const
    {
        return m_wndSize.y;
    }
    virtual void SetWidth(float width)
    {
        Place(m_wndPos, { width, m_wndSize.y });
    }
    [[nodiscard]]
    float GetWidth() const
    {
        return m_wndSize.x;
    }

    void SetVisible(bool vis)
    {
        if (m_bShowMe == vis)
            return;
        m_bShowMe = vis;
        Rearranged();
    }
    [[nodiscard]]
    bool GetVisible() const
    {
        return m_bShowMe;
    }
    void SetAlignment(EWindowAlignment al)
    {
        if (m_alignment == al)
            return;
        m_alignment = al;
        Moved();
    }
    [[nodiscard]]
    EWindowAlignment GetAlignment() const
    {
        return m_alignment;
    }
    [[nodiscard]]
    Frect GetWndRect() const
    {
        Frect r;
        GetWndRect(r);
        return r;
    }
    void GetWndRect(Frect& res) const
    {
        switch (m_alignment)
        {
        case waNone:
        case waLeft:
        {
            res.set(m_wndPos.x, m_wndPos.y, m_wndPos.x + m_wndSize.x, m_wndPos.y + m_wndSize.y);
            break;
        }
        case waCenter:
        {
            float half_w = m_wndSize.x / 2.0f;
            float half_h = m_wndSize.y / 2.0f;
            res.set(m_wndPos.x - half_w, m_wndPos.y - half_h, m_wndPos.x + half_w, m_wndPos.y + half_h);
            break;
        }
        case waRight:
        {
            res.set(UI_BASE_WIDTH - m_wndSize.x, m_wndPos.y, UI_BASE_WIDTH, m_wndPos.y + m_wndSize.y);
            break;
        }
        case waTop:
        {
            res.set(m_wndPos.x, 0.f, m_wndPos.x + m_wndSize.x, m_wndSize.y);
            break;
        }
        case waBottom:
            res.set(m_wndPos.x, UI_BASE_HEIGHT - m_wndSize.y, m_wndPos.x + m_wndSize.x, UI_BASE_HEIGHT);
            break;
        default: NODEFAULT;
        }
    }

    void MoveWndDelta(float dx, float dy)
    {
        Place({ m_wndPos.x + dx, m_wndPos.y + dy }, m_wndSize);
    }

    void MoveWndDelta(const Fvector2& d)
    {
        MoveWndDelta(d.x, d.y);
    }

    ////////////////////////////////////
    //работа с дочерними и родительскими окнами
    virtual void AttachChild(CUIWindow* pChild);
    virtual void DetachChild(CUIWindow* pChild);
    virtual void DetachAll();

    [[nodiscard]]
    virtual bool IsChild(CUIWindow* pPossibleChild) const;

    [[nodiscard]]
    auto GetChildNum() const { return m_ChildWndList.size(); }

    [[nodiscard]]
    CUIWindow* GetParent() const { return m_pParentWnd; }
    void SetParent(CUIWindow* pNewParent);

    [[nodiscard]]
    CUIWindow* GetWindowBeforeParent(const CUIWindow* parent)
    {
        CUIWindow* result = this;
        for (CUIWindow* it = GetParent(); it; it = it->GetParent())
        {
            if (it == parent)
                return result;
            result = it;
        }
        return nullptr;
    }

    //получить окно самого верхнего уровня
    [[nodiscard]]
    CUIWindow* GetTop()
    {
        if (m_pParentWnd == nullptr)
            return this;
        return m_pParentWnd->GetTop();
    }
    //получить окно самого верхнего уровня
    [[nodiscard]]
    const CUIWindow* GetTop() const
    {
        if (m_pParentWnd == nullptr)
            return this;
        return m_pParentWnd->GetTop();
    }

    virtual bool OnKeyboardAction(int dik, EUIMessages keyboard_action);
    virtual bool OnTextInput(pcstr text);

    virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action);
    // The scrolling stick moves what lies at the point, counted as in OnMouseAction, by so much of the layout, down when it is
    // above nought. False: nothing there scrolls, and the stick turns the wheel instead.
    virtual bool ScrollAt(const Fvector2& at, float by);
    virtual void OnMouseMove();
    virtual void OnMouseScroll(float iDirection);
    virtual bool OnDbClick();
    virtual bool OnMouseDown(int mouse_btn);
    virtual void OnMouseUp(int mouse_btn);

    virtual bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action);

    // What a narrator calls it, and what it is set to; empty: its pieces say it.
    virtual xr_string Spoken() const { return {}; }
    virtual xr_string SpokenValue() const { return {}; }

    virtual void OnFocusReceive();
    virtual void OnFocusLost();

    //захватить/освободить мышь окном
    //сообщение посылается дочерним окном родительскому
    void SetCapture(CUIWindow* pChildWindow, bool capture_status);

    [[nodiscard]]
    CUIWindow* GetMouseCapturer() const { return m_pMouseCapturer; }

    //окошко, которому пересылаются сообщения,
    //если NULL, то шлем на GetParent()
    void SetMessageTarget(CUIWindow* pWindow);

    [[nodiscard]]
    CUIWindow* GetMessageTarget();

    void SetKeyboardCapture(CUIWindow* pChildWindow, bool capture_status);

    [[nodiscard]]
    CUIWindow* GetKeyboardCapturer() const { return m_pKeyboardCapturer; }

    //обработка сообщений не предусмотреных стандартными обработчиками
    //ф-ция должна переопределяться
    // pWnd - указатель на окно, которое послало сообщение
    // pData - указатель на дополнительные данные, которые могут понадобиться
    virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr);

    virtual void Enable(bool status)
    {
        if (m_bIsEnabled == status)
            return;
        m_bIsEnabled = status;
        ++s_order; // what can be chosen is another now
        Stale();
    }

    [[nodiscard]]
    bool IsEnabled() const { return m_bIsEnabled; }

    // A window that shows a part of what lies in it and moves it under a scroll bar. Reveal moves it by as little as shows
    // `inner` whole.
    [[nodiscard]]
    virtual bool Scrolls() const { return false; }
    virtual void Reveal(const CUIWindow& /*inner*/) {}
    // Its things stand in rows: a step up or down goes to the nearest row of it before it leaves.
    [[nodiscard]]
    virtual bool HasRows() const { return Scrolls(); }
    // Whether the wheel may change the value of a control here: in a list, and from the stick of a gamepad, it only scrolls.
    [[nodiscard]]
    bool TakesWheel() const;

    [[nodiscard]]
    bool IsFocusValuable(const CUIWindow* top_parent, const CUIWindow* locker) const
    {
        bool valuable;
        bool child_of_locker{};
        const CUIWindow* it = this;

        for (;; it = it->GetParent())
        {
            valuable = it->IsShown() && it->IsEnabled();
            if (it == locker)
                child_of_locker = true;
            if (!valuable || !it->GetParent())
                break;
        }

        if (locker && !child_of_locker)
            return false;
        if (top_parent && top_parent != it)
            return false;
        return valuable;
    }

    //убрать/показать окно и его дочерние окна
    virtual void Show(bool status)
    {
        SetVisible(status);
        Enable(status);
    }

    [[nodiscard]]
    virtual bool IsShown() const { return GetVisible(); }

    void ShowChildren(bool show);

    //абсолютные координаты
    void GetAbsoluteRect(Frect& r) const { r = AbsoluteRect(); }

    void GetAbsolutePos(Fvector2& p) const
    {
        Frect abs;
        GetAbsoluteRect(abs);
        p.set(abs.lt.x, abs.lt.y);
    }

    [[nodiscard]]
    Fvector2 GetAbsoluteCenterPos() const
    {
        Frect abs;
        GetAbsoluteRect(abs);
        auto size = GetWndSize();
        size.div(2.0f);
        return { abs.lt.x + size.x, abs.lt.y + size.y };
    }

    // Puts the window into the drawing: what it drew before while nothing of it changed, else drawn anew. Every window is
    // drawn by this call; Draw is what it does then.
    void Paint();
    // What the window shows is no longer what it drew. Called by every setter that changed something; a window drawn from
    // what is not told by setters calls it itself.
    void Stale()
    {
        const UIRecord* inner = nullptr;
        for (CUIWindow* w = this; w && !w->m_stale; inner = &w->m_record, w = w->m_pParentWnd)
        {
            // The window that draws itself now shows what it changes on the way.
            if (w == UICanvas::Drawing())
            {
                UICanvas::Touched(inner);
                return;
            }
            w->m_stale = true;
            // Nobody sees it. SetVisible marks the parent.
            if (!w->m_bShowMe)
                return;
        }
    }
    // For a window that draws the children of this one in its place.
    void Painted() { m_stale = false; }
    [[nodiscard]]
    bool IsStale() const { return m_stale; }

    // прорисовка окна
    virtual void Draw();
    virtual void Draw(float x, float y);

    // Moves and tints the window with all in it without drawing anything anew. The place of the window stays: the cursor
    // finds it where it will come to rest. The offset is in units of the interface.
    void SetMotion(const Fvector2& offset, u32 tint = 0xFFFFFFFF);
    // Shows the window with all in it in another size, in the same way. The motion counts inside of it.
    void SetScale(const UISpace& space);
    float Scale() const { return m_space.scale; }
    // How many times any window was moved so: a texture windows are drawn into is drawn again after it.
    static u32 Motions() { return s_motions; }

    // Runs once a frame for a window that is awake, and for every shown one when the cursor may stand over another.
    virtual void Update();
    enum EAwake : u8
    {
        awOwn = 1 << 0,
        awCursor = 1 << 1, // the cursor stands over it
        awColor = 1 << 2, // a light animation plays
        awShape = 1 << 3,
    };
    // A window whose Update does work of its own every frame while it is shown says so; all others sleep.
    void StayAwake(bool awake, EAwake why = awOwn)
    {
        const u8 before = std::exchange(m_awake_self, awake ? u8(m_awake_self | why) : u8(m_awake_self & ~why));
        if (!before != !m_awake_self)
            Wake(awake ? 1 : -1);
    }
    [[nodiscard]]
    bool IsAwake() const { return m_awake != 0; }
    // Of all windows so far: what the cursor stands over may have changed with it.
    static u32 Arrangement() { return s_layout + s_order; }

    // для перевода окна и потомков в исходное состояние
    virtual void Reset();
    void ResetAll();

    virtual void SetFont(CGameFont* /*pFont*/) {}

    [[nodiscard]]
    virtual CGameFont* GetFont()
    {
        if (m_pParentWnd)
            return m_pParentWnd->GetFont();

        return nullptr;
    }

    using WINDOW_LIST = ui_list<CUIWindow*>;

    [[nodiscard]]
    WINDOW_LIST& GetChildWndList() { return m_ChildWndList; }
    [[nodiscard]]
    const WINDOW_LIST& GetChildWndList() const { return m_ChildWndList; }

    [[nodiscard]]
    bool IsAutoDelete() const { return m_bAutoDelete; }
    void SetAutoDelete(bool auto_delete) { m_bAutoDelete = auto_delete; }

    // Name of the window
    [[nodiscard]]
    shared_str WindowName() const { return m_windowName; }
    void SetWindowName(pcstr wn) { m_windowName = wn; }

    CUIWindow* FindChild(const shared_str name);

    [[nodiscard]]
    virtual bool IsUsingCursorRightNow() const { return false; }

    [[nodiscard]]
    bool CursorOverWindow() const { return m_bCursorOverWindow; }

    [[nodiscard]]
    u32 FocusReceiveTime() const { return m_dwFocusReceiveTime; }

    [[nodiscard]]
    bool GetCustomDraw() const { return m_bCustomDraw; }
    void SetCustomDraw(bool b) { Change(m_bCustomDraw, b); }

    [[nodiscard]]
    pcstr GetDebugType() override { return "CUIWindow"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;
    void FillDebugInfo() override;

    // A look drawn by the xms_ui_shape shader in place of the window's texture or frame
    // (UIShapeStyle.h), from the layout's shape="style" attribute or <shape> node.
    void SetShapeSkin(std::unique_ptr<SUIShapeSkin> skin);
    [[nodiscard]]
    SUIShapeSkin* GetShapeSkin() const { return m_shapeSkin.get(); }
    // The skin alone, outside Draw, its next Draw untouched (the loading screen's pictures: UILoadingScreen).
    void DrawShapeSkinAlone()
    {
        if (DrawShapeSkin())
            m_shapeSkinDrawn = false;
    }

protected:
    // Takes the value; the window is stale when it is another one.
    template <class Field, class Value>
    bool Change(Field& field, const Value& value)
    {
        if (field == static_cast<const Field&>(value))
            return false;
        field = value;
        Stale();
        return true;
    }

    // The look of the skin that shows now: a button answers by its state.
    [[nodiscard]]
    virtual u8 ShapeLook() const { return 0; }
    // What the skin's colours are multiplied by: a static's texture colour, so a light animation
    // or a condition colour tints the shape exactly as it would tint the texture.
    [[nodiscard]]
    virtual u32 ShapeTint() const { return 0xFFFFFFFF; }
    // Where the skin is drawn; a check button's box is only the left of it.
    virtual void ShapeRect(Frect& rect) const { GetAbsoluteRect(rect); }
    // The window takes the look that stands for the picture it was given (UITheme::Picture); a look its layout gave it
    // stays. False: it has no look, the picture is drawn.
    bool TakeLookOf(pcstr piece);
    // Draws the skin's current look over the window; false when it has none. A window that draws
    // it from its own Draw keeps CUIWindow::Draw from drawing it a second time.
    bool DrawShapeSkin();
    // The window's texture is off: its skin is not drawn either, here or by CUIWindow::Draw.
    void SkipShapeSkin() { m_shapeSkinDrawn = m_shapeSkin != nullptr; }

    void SafeRemoveChild(CUIWindow* child)
    {
        auto it = std::find(m_ChildWndList.begin(), m_ChildWndList.end(), child);
        if (it != m_ChildWndList.end())
        {
            m_ChildWndList.erase(it);
            Rearranged();
        }
    }
    // The children are drawn in another order, or others of them.
    void Rearranged()
    {
        ++s_order;
        if (m_pParentWnd)
            m_pParentWnd->Stale();
        Stale();
    }

    bool m_bShowMe : 1 {};

    //флаг автоматического удаления во время вызова деструктора
    bool m_bAutoDelete : 1 {};

    // Is user input allowed
    bool m_bIsEnabled : 1 { true };

    // Если курсор над окном
    bool m_bCursorOverWindow : 1 {};
    bool m_bCustomDraw{};

    shared_str m_windowName;

    //список дочерних окон
    WINDOW_LIST m_ChildWndList;

    //указатель на родительское окно
    CUIWindow* m_pParentWnd{};

    //дочернее окно которое, захватило ввод мыши
    CUIWindow* m_pMouseCapturer{};

    //дочернее окно которое, захватило ввод клавиатуры
    CUIWindow* m_pKeyboardCapturer{};

    //кому шлем сообщения
    CUIWindow* m_pMessageTarget{};

    // Windows currently pointing their m_pMessageTarget at this one. A detached
    // options row can outlive the dialog it targets (auto_delete=false survives
    // DetachAll), so the dying target has to null their pointers itself.
    WINDOW_LIST m_targetedBy;

    // Последняя позиция мышки
    Fvector2 cursor_pos;

    //время прошлого клика мышки
    //для определения DoubleClick
    u32 m_dwLastClickTime;
    u32 m_dwFocusReceiveTime{};

public:
    // Where the window lies on the whole screen; kept until a window moves.
    const Frect& AbsoluteRect() const;
    void Place(const Fvector2& pos, const Fvector2& size)
    {
        if (pos.x == m_wndPos.x && pos.y == m_wndPos.y && size.x == m_wndSize.x && size.y == m_wndSize.y)
            return;
        m_wndPos = pos;
        m_wndSize = size;
        Moved();
    }

protected:
    // The window counts as one without the cursor until it is looked for again.
    void ForgetCursor()
    {
        m_bCursorOverWindow = false;
        StayAwake(false, awCursor);
        ++s_order;
        Stale();
    }

private:
    void Moved()
    {
        ++s_layout;
        // A child that was not drawn is stale already, and its parent has to draw it now.
        if (m_pParentWnd && m_bShowMe)
            m_pParentWnd->Stale();
        Stale();
    }
    void Wake(int by)
    {
        const bool before = m_awake != 0;
        m_awake += by;
        if (m_pParentWnd && before != (m_awake != 0))
            m_pParentWnd->Wake(by > 0 ? 1 : -1);
    }
    void Move(u32 tint);

    // Counts the changes of any window's place or parent: an absolute rectangle is good until the next one.
    inline static u32 s_layout = 1;
    inline static u32 s_motions{};
    inline static u32 s_order = 0; // what is shown, and in what order
    mutable u32 m_absolute_layout{};
    mutable Frect m_absolute{};

    UIRecord m_record;
    u32 m_motion{};      // the renderer's number of it; 0: the window never moved
    UIMotion m_moved;    // what it stands under now
    Fvector2 m_shift{};  // of SetMotion
    UISpace m_space;     // of SetScale
    u32 m_cursor_seen{}; // UICore::CursorStamp of the last look for it
    u16 m_awake{};       // itself and the children with anything awake
    u8 m_awake_self{};   // EAwake
    bool m_stale{true};

    EWindowAlignment m_alignment{};
    Fvector2 m_wndPos{};
    Fvector2 m_wndSize{};

    static PPModeHandler m_ppModeHandler;
    static DestroyHandler m_destroyHandler;
    bool m_bPP{};
    bool m_shapeSkinDrawn{};
    bool m_shapeSkinOfPicture{};
    std::unique_ptr<SUIShapeSkin> m_shapeSkin;

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// A value a window draws: the window is stale when it becomes another one.
template <class T>
class UIShown
{
    CUIWindow& m_window;
    T m_value;

public:
    explicit UIShown(CUIWindow* window, const T& value = {}) : m_window(*window), m_value(value) {}

    UIShown(const UIShown&) = delete;
    UIShown& operator=(const UIShown& other) { return *this = other.m_value; }

    operator const T&() const { return m_value; }
    const T* operator->() const { return &m_value; }
    friend bool operator==(const UIShown& shown, T value) requires std::is_enum_v<T> { return shown.m_value == value; }
    UIShown& operator=(const T& value)
    {
        if (!(m_value == value))
        {
            m_value = value;
            m_window.Stale();
        }
        return *this;
    }
    // To change a part of it.
    T& Edit()
    {
        m_window.Stale();
        return m_value;
    }
};


bool fit_in_rect(CUIWindow* w, Frect const& vis_rect, float border = 0.0f, float dx16pos = 0.0f);

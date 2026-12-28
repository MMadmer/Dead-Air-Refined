#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrUICore/Paint/UICanvas.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/ui_defs.h"

class CUIDragItem;
class CUIDragDropListEx;
class CUICellItem;
class CUIProgressBar;

// What a list draws by the thing in the hand; it moves with it.
class XR_NOVTABLE ICustomDrawDragItem
{
public:
    virtual ~ICustomDrawDragItem() = 0;
    virtual void OnDraw(CUIDragItem* drag_item) = 0;
};

inline ICustomDrawDragItem::~ICustomDrawDragItem() = default;

// A remembered cell: empty once the cell is deleted, whoever deletes it.
class CUICellItemRef
{
    friend class CUICellItem;

    CUICellItem* m_cell{};
    CUICellItemRef* m_next{};

public:
    CUICellItemRef() = default;
    CUICellItemRef(const CUICellItemRef&) = delete;
    CUICellItemRef& operator=(const CUICellItemRef&) = delete;
    ~CUICellItemRef() { *this = nullptr; }

    CUICellItemRef& operator=(CUICellItem* cell);
    operator CUICellItem*() const { return m_cell; }
    CUICellItem* operator->() const { return m_cell; }
};

// A thing in a list: its picture, the number of those that lie in one cell, how worn it is and the sign of an upgrade.
class CUICellItem : public CUIStatic
{
    using inherited = CUIStatic;

    friend class CUICellItemRef;
    CUICellItemRef* m_refs{};

    ui::ItemView m_view;
    xr_vector<CUICellItem*> m_childs;
    CUIDragDropListEx* m_pParentList{};

    // The nodes of actor_menu_cell.xml, made when there is something to show.
    CUIStatic* m_text{};
    CUIStatic* m_upgrade{};
    CUIProgressBar* m_wear{};
    Fvector2 m_text_margin{}, m_text_size{}, m_wear_margin{};
    float m_wear_width{};

    UIShown<bool> m_carried{this};
    u32 m_pressed_at{}; // the button of the choice over it; 0: it is up

    void PlaceParts();
    bool InSight() const;

protected:
    // The number and the sign of an upgrade.
    virtual void UpdateItemText();
    void ShowCount(int count); // 0: no number

public:
    explicit CUICellItem(const ui::ItemView& view);
    ~CUICellItem() override;

    using inherited::Show;
    virtual void Show(const ui::ItemView& view);
    [[nodiscard]] const ui::ItemView& view() const { return m_view; }
    [[nodiscard]] u16 id() const { return m_view.id; }
    xr_string Spoken() const override;

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    void Draw() override;
    void DrawTexture() override;
    void Update() override;
    void OnFocusReceive() override;

    [[nodiscard]] u32 ChildsCount() const { return u32(m_childs.size()); }
    void PushChild(CUICellItem* cell);
    // Takes one out of the stack: `needed`, or the thing of the cell itself, which shows the next one then.
    CUICellItem* PopChild(CUICellItem* needed);
    CUICellItem* Child(u32 idx) const { return m_childs[idx]; }
    [[nodiscard]] bool HasChild(const CUICellItem* cell) const;
    // Whether the two may lie in one cell.
    virtual bool EqualTo(CUICellItem* other);

    // in cells of the grid
    [[nodiscard]] virtual const Ivector2& GetGridSize() const { return m_view.size; }
    // By a gamepad the thing is held by its middle and goes from place to place.
    virtual CUIDragItem* CreateDragItem(bool by_pad);

    CUIDragDropListEx* OwnerList() const { return m_pParentList; }
    void SetOwnerList(CUIDragDropListEx* list);
    void UpdateConditionProgressBar();
    // How worn a thing is, or how much is left of one used in parts, on a scale no longer than `width`; `steps` of wear
    // on a scale that is a picture.
    static void ShowWear(CUIProgressBar& bar, const ui::ItemView& view, float width, float steps);
    // Those that lie in the cell have changed.
    void Recount() { UpdateItemText(); }
    void Mark(bool status) { m_cur_mark = status; }
    // It is in the hand: here lie those that are left of it.
    void Carry(bool carried);

    pcstr GetDebugType() override { return "CUICellItem"; }

    static CUICellItem* m_mouse_selected_item;
    UIShown<bool> m_selected{this};
    UIShown<bool> m_select_armament{this};
    UIShown<bool> m_select_equipped{this};
    UIShown<bool> m_cur_mark{this};
    // What the owner says of it: CUIDragDropListEx::ECellState.
    UIShown<u8> m_state{this};
    // Hidden by the owner list's filter: still in the list, but out of the grid
    bool m_filtered_out{};
    // Of its left top corner in the grid of its list; set by the list.
    Ivector2 m_place{-1, -1};
};

// The thing in the player's hand, over every window. It is drawn once and moves.
class CUIDragItem final : public CUIWindow, public pureRender
{
    using inherited = CUIWindow;

    const ui::ItemView m_view;
    const bool m_by_pad;
    bool m_button_down{};
    CUICellItemRef m_pParent;
    Fvector2 m_pos_offset{};
    CUIDragDropListEx* m_back_list{};
    std::unique_ptr<ICustomDrawDragItem> m_custom_draw;
    UISurface m_surface;

    void Put();

public:
    // `rect`: where it is taken from.
    CUIDragItem(CUICellItem* parent, const Frect& rect, bool by_pad);
    ~CUIDragItem() override;
    // The item is the owner of `c`; none: nothing is drawn by it.
    void SetCustomDraw(ICustomDrawDragItem* c);

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    void Draw() override;
    void OnRender() override;

    CUICellItem* ParentItem() const { return m_pParent; }
    [[nodiscard]] bool ByPad() const { return m_by_pad; }
    void SetBackList(CUIDragDropListEx* l);
    CUIDragDropListEx* BackList() const { return m_back_list; }
    // Of its left top corner now, and of the middle of its left top cell.
    Fvector2 GetPosition() const;
    Fvector2 GetFirstCell() const;
    [[nodiscard]] u16 id() const { return m_view.id; }

    pcstr GetDebugType() override { return "CUIDragItem"; }
};

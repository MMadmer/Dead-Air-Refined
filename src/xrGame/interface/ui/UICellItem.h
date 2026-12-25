#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrUICore/Static/UIStatic.h"
#include "interface/ui/UIItemPicture.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"

class CInventoryItem;
class CUIDragItem;
class CUIDragDropListEx;
class CUICellItem;
class CUIProgressBar;

class XR_NOVTABLE ICustomDrawCellItem
{
public:
    virtual ~ICustomDrawCellItem() = 0;
    virtual void OnDraw(CUICellItem* cell) = 0;
};

inline ICustomDrawCellItem::~ICustomDrawCellItem() = default;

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

class CUICellItem : public CUIStatic
{
private:
    using inherited = CUIStatic;

    friend class CUICellItemRef;
    CUICellItemRef* m_refs{};

protected:
    xr_vector<CUICellItem*> m_childs;
    ObjectRef<CInventoryItem> m_item;

    CUIDragDropListEx* m_pParentList;
    CUIProgressBar* m_pConditionState;
    Ivector2 m_grid_size;
    ICustomDrawCellItem* m_custom_draw;
    int m_accelerator;
    CUIStatic* m_text;
    CUIStatic* m_upgrade;
    Fvector2 m_upgrade_pos;

    virtual void UpdateItemText();
    void init();

public:
    CUICellItem();
    ~CUICellItem() override;

    virtual bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    virtual void Draw() override;
    virtual void Update() override;
    virtual void OnAfterChild(CUIDragDropListEx* parent_list){};

    // The item the cell shows: none in a cell of its own kind, and none any more once the item is gone. Whoever owns the
    // cell takes it away then.
    [[nodiscard]] CInventoryItem* item() const { return m_item; }
    [[nodiscard]] bool outlived_its_item() const { return m_item.lost(); }

    u32 ChildsCount();
    void PushChild(CUICellItem*);
    CUICellItem* PopChild(CUICellItem*);
    CUICellItem* Child(u32 idx) { return m_childs[idx]; };
    bool HasChild(CUICellItem* item);
    virtual bool EqualTo(CUICellItem* itm);
    IC const Ivector2& GetGridSize() { return m_grid_size; }; // size in grid
    IC void SetAccelerator(int dik) { m_accelerator = dik; };
    IC int GetAccelerator() const { return m_accelerator; };
    virtual CUIDragItem* CreateDragItem();

    CUIDragDropListEx* OwnerList() { return m_pParentList; }
    void SetOwnerList(CUIDragDropListEx* p);
    void UpdateConditionProgressBar();
    void SetCustomDraw(ICustomDrawCellItem* c);
    void Mark(bool status);
    CUIStatic& get_ui_text() const { return *m_text; }
    virtual bool IsHelper() { return false; }
    virtual void SetIsHelper(bool is_helper) {}

    pcstr GetDebugType() override { return "CUICellItem"; }

public:
    static CUICellItem* m_mouse_selected_item;
    int m_index;
    u32 m_drawn_frame;
    bool m_b_destroy_childs;
    bool m_selected;
    bool m_select_armament;
    bool m_select_equipped{};
    bool m_cur_mark;
    bool m_has_upgrade;
    // Hidden by the owner list's filter: still in the list, but out of the grid
    bool m_filtered_out{};
    u8 m_select_mode{};
};

class CUIDragItem final : public CUIWindow, public pureRender, public pureFrame
{
    using inherited = CUIWindow;
    CUIItemIcon m_static;
    CUICellItem* m_pParent;
    Fvector2 m_pos_offset;
    CUIDragDropListEx* m_back_list{};
    ICustomDrawDragItem* m_custom_draw{};

public:
    CUIDragItem(CUICellItem* parent);
    virtual void Init(const ui_shader& sh, const Frect& rect, const Frect& text_rect);
    virtual ~CUIDragItem();
    void SetCustomDraw(ICustomDrawDragItem* c);

    CUIItemIcon* wnd() { return &m_static; }
    virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    virtual void Draw() override;

    virtual void OnRender() override;
    virtual void OnFrame() override;

    CUICellItem* ParentItem() { return m_pParent; }
    void SetBackList(CUIDragDropListEx* l);
    CUIDragDropListEx* BackList() { return m_back_list; }
    Fvector2 GetPosition();

    pcstr GetDebugType() override { return "CUIDragItem"; }
};

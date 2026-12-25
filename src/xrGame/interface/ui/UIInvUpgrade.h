////////////////////////////////////////////////////////////////////////////
//	Module 		: UIInvUpgrade.h
//	Created 	: 08.11.2007
//  Modified 	: 13.03.2009
//	Author		: Evgeniy Sokolov, Prishchepa Sergey
//	Description : inventory upgrade UI class
////////////////////////////////////////////////////////////////////////////

#include "base/upgrade_graph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;

#ifndef UI_INVENTORY_UPGRADE_H_INCLUDED
#define UI_INVENTORY_UPGRADE_H_INCLUDED

#include "xrUICore/Static/UIStatic.h"

#include "xrUICore/XML/xrUIXmlParser.h"
#include "interface/ui/UIXmlInit.h"
#include "base/upgrade_graph.h"

class CUIStatic;
class CUIInventoryUpgradeWnd;
class CInventoryItem;
class CUIUpgradePoint;

class UIUpgrade final : public CUIWindow
{
private:
    using Upgrade_type = const UpgradeGraph::Upgrade;
    using inherited = CUIWindow;

public:
    enum ButtonState
    {
        BUTTON_FREE = 0,
        BUTTON_PRESSED,
        BUTTON_DPRESSED,
        BUTTON_FOCUSED
    };

public:
    enum ViewState
    {
        STATE_ENABLED = 0,
        STATE_FOCUSED,
        STATE_TOUCHED,
        STATE_SELECTED,
        STATE_UNKNOWN,

        STATE_DISABLED_PARENT,
        STATE_DISABLED_GROUP,
        STATE_DISABLED_PREC_MONEY,
        STATE_DISABLED_PREC_QUEST,
        STATE_DISABLED_FOCUSED,

        STATE_COUNT
    };

    enum Layer
    {
        LAYER_ITEM = 0,
        LAYER_COLOR,
        LAYER_BORDER,
        LAYER_INK,
        LAYER_POINT,
        LAYER_COUNT
    };

public:
    Fvector2 offset;

private:
    CUIInventoryUpgradeWnd* m_parent_wnd;

    CUIStatic* m_item;
    CUIStatic* m_color;
    Upgrade_type* m_upgrade{}; // none in a cell that the item leaves empty
    bool m_highlight{};

protected:
    Ivector2 m_scheme_index;

    ButtonState m_button_state;

    ViewState m_state;
    ViewState m_prev_state;

    bool m_state_lock;

public:
    UIUpgrade(CUIInventoryUpgradeWnd* parent_wnd, bool cellBorder);
    ~UIUpgrade() override;

    void init_upgrade(Upgrade_type* upgrade, CInventoryItem& item);

    void load_from_xml(CUIXml& ui_xml, int i_column, int i_cell, Frect const* t_cell_border, Frect const& t_cell_item);
    void set_texture(Layer layer, LPCSTR texture);

    void Draw() override;
    void Update() override;
    void Reset() override;

    void update_upgrade_state();
    void update_mask();
    void update_item(CInventoryItem* inv_item);

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    virtual void OnClick();
    bool OnDbClick() override;
    void OnRClick();

    void on_over_window();

    void highlight_relation(bool enable);
    void set_highlight(bool value) { m_highlight = value; }

    IC ButtonState get_button_state() const { return m_button_state; }
    void set_button_state(ButtonState state) { m_button_state = state; }
    IC Ivector2 const& get_scheme_index() const { return m_scheme_index; }
    Upgrade_type* get_upgrade() const { return m_upgrade; }
    CUIInventoryUpgradeWnd* get_upgrade_window() { return m_parent_wnd; }
    void attach_point(CUIUpgradePoint* point);

    pcstr GetDebugType() override { return "CUIDragDropListEx"; }

public:
    CUIUpgradePoint* m_point;
    CUIStatic* m_border;
    CUIStatic* m_ink;
};

class CUIUpgradePoint final : public CUIStatic
{
private:
    using inherited = CUIStatic;
    UIUpgrade* m_parent_upgrade{};

public:
    CUIUpgradePoint(UIUpgrade* upgr);
    void load_from_xml(CUIXml& ui_xml, int i_cell);
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    pcstr GetDebugType() override { return "CUIUpgradePoint"; }
};

#endif // UI_INVENTORY_UPGRADE_H_INCLUDED

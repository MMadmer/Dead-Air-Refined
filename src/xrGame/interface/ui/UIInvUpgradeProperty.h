////////////////////////////////////////////////////////////////////////////
//	Module 		: UIInvUpgradeProperty.h
//	Created 	: 22.11.2007
//  Modified 	: 13.03.2009
//	Author		: Evgeniy Sokolov, Prishchepa Sergey
//	Description : inventory upgrade property UIWindow class
////////////////////////////////////////////////////////////////////////////

#include "item/inventory_item.h"
#include "base/upgrade_graph.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIXml;

#ifndef UI_INVENTORY_UPGRADE_PROPERTY_H_INCLUDED
#define UI_INVENTORY_UPGRADE_PROPERTY_H_INCLUDED

#include "xrUICore/Static/UIStatic.h"
#include "item/inventory_item.h"
#include "base/upgrade_graph.h"

class UIProperty final : public CUIWindow
{
private:
    using inherited = CUIWindow;
    using ItemUpgrades_type = CInventoryItem::Upgrades_type;

protected:
    shared_str m_property_id;

    CUIStatic* m_ui_icon{};
    CUIStatic* m_ui_text{};

public:
    UIProperty();

    void init_from_xml(CUIXml& ui_xml, const UpgradeGraph::Property& property);
    const UpgradeGraph::Property* get_property() const;

    bool compute_value(ItemUpgrades_type const& item_upgrades);
    bool show_result(LPCSTR values);

    pcstr GetDebugType() override { return "UIProperty"; }
}; // class UIProperty

// =========================================================================================

class UIInvUpgPropertiesWnd final : public CUIWindow
{
private:
    using inherited = CUIWindow;
    using Upgrade_type = const UpgradeGraph::Upgrade;
    using Properties_type = xr_vector<UIProperty*>;
    using ItemUpgrades_type = CInventoryItem::Upgrades_type;

protected:
    Properties_type m_properties_ui;
    ItemUpgrades_type m_temp_upgrade_vector;
    CUIStatic* m_Upgr_line;

public:
    UIInvUpgPropertiesWnd();
    ~UIInvUpgPropertiesWnd() override;
    bool init_from_xml(LPCSTR xml_name);

    void set_upgrade_info(Upgrade_type& upgrade);
    void set_item_info(CInventoryItem& item);

    pcstr GetDebugType() override { return "UIInvUpgPropertiesWnd"; }

protected:
    void set_info(ItemUpgrades_type const& item_upgrades);

}; // class UIInvUpgPropertiesWnd

#endif // UI_INVENTORY_UPGRADE_PROPERTY_H_INCLUDED

////////////////////////////////////////////////////////////////////////////
//	Module 		: UIInvUpgradeInfo.h
//	Created 	: 21.11.2007
//  Modified 	: 13.03.2009
//	Author		: Evgeniy Sokolov, Prishchepa Sergey
//	Description : inventory upgrade UI info window class
////////////////////////////////////////////////////////////////////////////

#include "base/upgrade_graph.h"
#include "xrUICore/Windows/UIWindow.h"

#ifndef UI_INVENTORY_UPGRADE_INFO_H_INCLUDED
#define UI_INVENTORY_UPGRADE_INFO_H_INCLUDED

#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "base/upgrade_graph.h"

class CUIStatic;
class CUIFrameWindow;
class UIInvUpgPropertiesWnd;
class CInventoryItem;

class UIInvUpgradeInfo final : public CUIWindow
{
private:
    using inherited = CUIWindow;
    using Upgrade_type = const UpgradeGraph::Upgrade;

public:
    UIInvUpgradeInfo();

    void init_from_xml(LPCSTR xml_name);
    bool init_upgrade(Upgrade_type* upgr, CInventoryItem* inv_item);
    bool is_upgrade() const { return m_upgrade != nullptr; }
    IC Upgrade_type* get_upgrade() const { return m_upgrade; }
    void Draw() override;

    pcstr GetDebugType() override { return "UIInvUpgradeInfo"; }

protected:
    Upgrade_type* m_upgrade{};
    CUIFrameWindow* m_background{};

    UIInvUpgPropertiesWnd* m_properties_wnd{};

    CUIStatic* m_name{};
    CUIStatic* m_cost{};
    CUIStatic* m_desc{};
    CUIStatic* m_prereq{};

}; // class UIInvUpgradeInfo

#endif // UI_INVENTORY_UPGRADE_INFO_H_INCLUDED

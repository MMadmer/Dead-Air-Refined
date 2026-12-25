////////////////////////////////////////////////////////////////////////////
//	Module 		: UIInvUpgradeProperty.cpp
//	Created 	: 22.11.2007
//  Modified 	: 13.03.2009
//	Author		: Evgeniy Sokolov, Prishchepa Sergey
//	Description : inventory upgrade property UIWindow class implementation
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "interface/ui/UIInvUpgradeProperty.h"

#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "interface/ui/UIXmlInit.h"

#include "item/upgrade_rules.h"
#include "interface/ui/UIHelper.h"
#include "xrUICore/XML/UIXmlInitBase.h"

UIProperty::UIProperty() : CUIWindow(UIProperty::GetDebugType()) {}

void UIProperty::init_from_xml(CUIXml& ui_xml, const UpgradeGraph::Property& property)
{
    CUIXmlInit::InitWindow(ui_xml, "properties", 0, this);
    SetWndPos(Fvector2().set(0, 0));

    m_ui_icon = UIHelper::CreateStatic(ui_xml, "properties:icon", this);
    m_ui_text = UIHelper::CreateStatic(ui_xml, "properties:text", this);

    m_property_id = property.id;
    m_ui_icon->InitTexture(property.icon.c_str());
    m_ui_icon->SetTextureColor(property.color);
}

const UpgradeGraph::Property* UIProperty::get_property() const { return upgrade_graph()->find_property(m_property_id); }

bool UIProperty::compute_value(ItemUpgrades_type const& item_upgrades)
{
    const UpgradeGraph& graph = *upgrade_graph();
    const UpgradeGraph::Property* property = get_property();
    if (!property)
        return false;

    string2048 sections{};
    for (const shared_str& id : item_upgrades)
    {
        const UpgradeGraph::Upgrade* upgrade = graph.find(id);
        if (!upgrade)
            continue;
        for (const UpgradeGraph::Index index : upgrade->properties)
        {
            if (index == UpgradeGraph::none || &graph.property(index) != property)
                continue;
            if (sections[0])
                xr_strcat(sections, ", ");
            xr_strcat(sections, upgrade->section.c_str());
        }
    }
    return sections[0] && show_result(sections);
}

bool UIProperty::show_result(LPCSTR values)
{
    const UpgradeGraph::Property* property = get_property();
    const pcstr text = property ? upgrades::description(*property, values) : "";
    m_ui_text->SetText(text);
    return text[0] != 0;
}

// =================== UIPropertiesWnd =====================================================

UIInvUpgPropertiesWnd::UIInvUpgPropertiesWnd()
    : CUIWindow(UIInvUpgPropertiesWnd::GetDebugType())
{
    m_properties_ui.reserve(15);
    m_temp_upgrade_vector.reserve(1);
    m_Upgr_line = nullptr;
}

UIInvUpgPropertiesWnd::~UIInvUpgPropertiesWnd() { delete_data(m_properties_ui); }

bool UIInvUpgPropertiesWnd::init_from_xml(LPCSTR xml_name)
{
    CUIXml ui_xml;
    if (!ui_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name, false))
        return false;

    XML_NODE stored_root = ui_xml.GetLocalRoot();
    XML_NODE node = ui_xml.NavigateToNode("upgrade_info", 0);
    ui_xml.SetLocalRoot(node);

    CUIXmlInit::InitWindow(ui_xml, "properties", 0, this);

    m_Upgr_line = UIHelper::CreateStatic(ui_xml, "properties:upgr_line", this, false);

    for (const UpgradeGraph::Property& property : upgrade_graph()->properties())
    {
        UIProperty* ui_property = xr_new<UIProperty>();
        ui_property->init_from_xml(ui_xml, property);
        m_properties_ui.push_back(ui_property);
        AttachChild(ui_property);
    }
    ui_xml.SetLocalRoot(stored_root);
    return true;
}

void UIInvUpgPropertiesWnd::set_info(ItemUpgrades_type const& item_upgrades)
{
    Fvector2 new_size;
    new_size.x = GetWndSize().x;
    new_size.y = 0.0f;
    if (m_Upgr_line)
        new_size.y = m_Upgr_line->GetWndSize().y + 3.0f;

    Properties_type::iterator ib = m_properties_ui.begin();
    Properties_type::iterator ie = m_properties_ui.end();
    for (; ib != ie; ++ib)
    {
        UIProperty* ui_property = (*ib);
        ui_property->Show(false);

        if (ui_property->compute_value(item_upgrades))
        {
            ui_property->SetWndPos(Fvector2().set(ui_property->GetWndPos().x, new_size.y));
            new_size.y += ui_property->GetWndSize().y;
            ui_property->Show(true);
        }
    }
    new_size.y += 10.0f;
    SetWndSize(new_size);
}

void UIInvUpgPropertiesWnd::set_upgrade_info(Upgrade_type& upgrade)
{
    if (!upgrade.known)
    {
        SetWndSize(Fvector2().set(0, 0));
        return;
    }

    m_temp_upgrade_vector.clear();
    m_temp_upgrade_vector.push_back(upgrade.id);
    set_info(m_temp_upgrade_vector);
}

void UIInvUpgPropertiesWnd::set_item_info(CInventoryItem& item) { set_info(item.upgardes()); }

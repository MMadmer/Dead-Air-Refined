////////////////////////////////////////////////////////////////////////////
//	Module 		: UIInventoryUpgradeWnd.cpp
//	Created 	: 06.10.2007
//  Modified 	: 13.03.2009
//	Author		: Evgeniy Sokolov, Prishchepa Sergey
//	Description : inventory upgrade UI window class implementation
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "Common/object_broker.h"
#include "interface/ui/UIInventoryUpgradeWnd.h"

#include "xrUICore/XML/xrUIXmlParser.h"
#include "interface/ui/UIXmlInit.h"
#include "xrScriptEngine/script_process.hpp"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "item/upgrade_rules.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UIItemInfo.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "interface/ui/UIHelper.h"
#include "xrUICore/ui_defs.h"
#include "item/Weapon.h"
#include "item/WeaponRPG7.h"
#include "item/CustomOutfit.h"
#include "item/ActorHelmet.h"
#include "object/script_game_object.h" //Alundaio
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "interface/ui/UICellItem.h"
#include "interface/ui/UIItemPicture.h"
#include "base/inventory_space.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/XML/UIXmlInitBase.h"

const LPCSTR g_inventory_upgrade_xml = "inventory_upgrade.xml";

namespace
{
constexpr u32 weaponConditionMagazineRemoved = 1u << 26;
}

CUIInventoryUpgradeWnd::Scheme::Scheme() {}
CUIInventoryUpgradeWnd::Scheme::~Scheme() { delete_data(cells); }
// =============================================================================================

CUIInventoryUpgradeWnd::CUIInventoryUpgradeWnd() : CUIWindow(CUIInventoryUpgradeWnd::GetDebugType())
{
}

CUIInventoryUpgradeWnd::~CUIInventoryUpgradeWnd()
{
    delete_data(m_schemes);
}

bool CUIInventoryUpgradeWnd::Init()
{
    CUIXml uiXml;
    if (!uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, g_inventory_upgrade_xml, false))
        return false;

    CUIXmlInit::InitWindow(uiXml, "main", 0, this);
    m_border_texture = uiXml.ReadAttrib("border", 0, "texture");
    m_ink_texture = uiXml.ReadAttrib("inking", 0, "texture");

    m_background = UIHelper::CreateStatic(uiXml, "background", this, false);
    if (uiXml.NavigateToNode("item_static", 0))
    {
        m_item = xr_new<CUIItemIcon>("item_static");
        m_item->SetAutoDelete(true);
        AttachChild(m_item);
        CUIXmlInit::InitStatic(uiXml, "item_static", 0, m_item);
    }
    m_back = UIHelper::CreateNormalWindow(uiXml, "back", this, false);
    m_scheme_wnd = UIHelper::CreateNormalWindow(uiXml, "scheme", this);

    m_item_info = xr_new<CUIItemInfo>();
    if (m_item_info->InitItemInfo("inventory_upgrade_info.xml"))
    {
        m_item_info->SetAutoDelete(true);
        AttachChild(m_item_info);
    }
    else
    {
        xr_delete(m_item_info);
    }

    m_btn_repair = UIHelper::Create3tButton(uiXml, "repair_button", this);
    CUIActorMenu* parent_wnd = smart_cast<CUIActorMenu*>(m_pParentWnd);
    if (parent_wnd)
    {
        // XXX: restore set_hind_wnd?
        //m_btn_repair->set_hint_wnd(parent_wnd->get_hint_wnd());
    }

    LoadCellsBacks(uiXml);
    LoadSchemes(uiXml);
    return true;
}

void CUIInventoryUpgradeWnd::InitInventory(CUICellItem* cellItem, bool can_upgrade)
{
    if (m_item_info)
        m_item_info->InitItem(cellItem);

    const PIItem item = cellItem ? cellItem->item() : nullptr;
    m_inv_item = {item, item ? &item->object() : nullptr};
    // Загружаем картинку
    if (m_item && item)
    {
        bool is_shader = false;
        if (smart_cast<CWeapon*>(item))
        {
            is_shader = true;
            m_item->SetShader(InventoryUtilities::GetWeaponUpgradeIconsShader());
            if (smart_cast<CWeaponRPG7*>(item))
                m_item->SetShader(InventoryUtilities::GetOutfitUpgradeIconsShader());
        }
        else if (smart_cast<CCustomOutfit*>(item) || smart_cast<CHelmet*>(item))
        {
            is_shader = true;
            m_item->SetShader(InventoryUtilities::GetOutfitUpgradeIconsShader());
        }

        if (is_shader)
        {
            Irect item_upgrade_grid_rect = item->GetUpgrIconRect();
            Frect texture_rect;
            texture_rect.lt.set(item_upgrade_grid_rect.lt.x, item_upgrade_grid_rect.lt.y);
            texture_rect.rb.set(item_upgrade_grid_rect.rb.x, item_upgrade_grid_rect.rb.y);
            texture_rect.rb.add(texture_rect.lt);
            m_item->GetUIStaticItem().SetTextureRect(texture_rect);
            m_item->SetItem(*item);
            m_item->TextureOn();
            m_item->SetStretchTexture(true);
            Fvector2 v_r = Fvector2().set(item_upgrade_grid_rect.rb.x, item_upgrade_grid_rect.rb.y);
            if (UI().is_widescreen())
                v_r.x *= 0.8f;

            m_item->GetUIStaticItem().SetSize(v_r);
            m_item->SetWidth(v_r.x);
            m_item->SetHeight(v_r.y);
            m_item->Show(true);
        }
        else
            m_item->Show(false);
    }
    else if (m_item)
        m_item->Show(false);

    m_scheme_wnd->DetachAll();
    m_scheme_wnd->Show(false);
    if (m_back)
    {
        m_back->DetachAll();
        m_back->Show(false);
    }
    m_btn_repair->Enable(false);

    if (ai().get_alife() && item)
    {
        if (install_item(*item, can_upgrade))
        {
            UpdateAllUpgrades();
        }
    }
}

// ------------------------------------------------------------------------------------------

void CUIInventoryUpgradeWnd::Show(bool status)
{
    inherited::Show(status);
    UpdateAllUpgrades();
}

void CUIInventoryUpgradeWnd::Update() { inherited::Update(); }
void CUIInventoryUpgradeWnd::Reset()
{
    for (Scheme* scheme : m_schemes)
    {
        for (auto& cell : scheme->cells)
        {
            cell->Reset();
            if (cell->m_point)
                cell->m_point->Reset();
        }
    }

    inherited::Reset();
    inherited::ResetAll();
}

void CUIInventoryUpgradeWnd::UpdateAllUpgrades()
{
    if (!m_current_scheme || !m_inv_item)
    {
        return;
    }

    for (auto& cell : m_current_scheme->cells)
        cell->update_item(m_inv_item);
}

void CUIInventoryUpgradeWnd::SetCurScheme(const shared_str& id)
{
    for (Scheme* scheme : m_schemes)
    {
        if (scheme->name._get() == id._get())
        {
            m_current_scheme = scheme;
            return;
        }
    }
    m_current_scheme = nullptr;
    Msg("! There is no scheme of upgrades [%s] in %s", id.c_str(), g_inventory_upgrade_xml);
}

bool CUIInventoryUpgradeWnd::install_item(CInventoryItem& inv_item, bool can_upgrade)
{
    m_scheme_wnd->DetachAll();
    if (m_back)
        m_back->DetachAll();
    const bool allow_repair =
        pSettings->read_if_exists<bool>(inv_item.m_section_id.c_str(), "allow_repair", true);
    CWeapon* weapon = smart_cast<CWeapon*>(&inv_item);
    const u32 repairableCondition = weapon ? weapon->GetConditionType() & ~weaponConditionMagazineRemoved : 0;
    m_btn_repair->Enable((inv_item.GetCondition() < 0.99f || repairableCondition != 0) && allow_repair);

    if (!can_upgrade)
    {
#ifdef DEBUG
        Msg("Inventory item <%s> cannot upgrade - Mechanic say.", inv_item.m_section_id.c_str());
#endif // DEBUG
        m_current_scheme = nullptr;
        return false;
    }

    m_graph = upgrade_graph();
    const UpgradeGraph::Item* item = m_graph->find_item(inv_item.m_section_id);
    if (!item)
    {
#ifdef DEBUG
        Msg("Inventory item <%s> does not contain upgrade scheme.", inv_item.m_section_id.c_str());
#endif // DEBUG
        m_current_scheme = nullptr;
        return false;
    }

    SetCurScheme(item->scheme);
    if (!m_current_scheme)
        return false;

    for (UIUpgrade* ui_item : m_current_scheme->cells)
    {
        Upgrade_type* upgrade = m_graph->find_cell(*item, ui_item->get_scheme_index());
        ui_item->init_upgrade(upgrade, inv_item);
        if (!upgrade)
            continue;

        m_scheme_wnd->AttachChild(ui_item);
        if (m_back && ui_item->m_point)
            m_back->AttachChild(ui_item->m_point);

        ui_item->set_texture(UIUpgrade::LAYER_ITEM, upgrade->icon.c_str());
        ui_item->set_texture(UIUpgrade::LAYER_POINT, m_point_textures[UIUpgrade::STATE_ENABLED].c_str()); // default
        ui_item->set_texture(UIUpgrade::LAYER_COLOR, m_cell_textures[UIUpgrade::STATE_ENABLED].c_str()); // default
        ui_item->set_texture(UIUpgrade::LAYER_BORDER, m_border_texture.c_str());
        ui_item->set_texture(UIUpgrade::LAYER_INK, m_ink_texture.c_str());
    }

    m_scheme_wnd->Show(true);
    if (m_item)
        m_item->Show(true);
    if (m_back)
        m_back->Show(true);

    UpdateAllUpgrades();
    return true;
}

UIUpgrade* CUIInventoryUpgradeWnd::FindUIUpgrade(Upgrade_type* upgr)
{
    if (!m_current_scheme || !upgr)
        return nullptr;

    for (UIUpgrade* cell : m_current_scheme->cells)
    {
        if (upgr == cell->get_upgrade())
        {
            return cell;
        }
    }
    return nullptr;
}

bool CUIInventoryUpgradeWnd::DBClickOnUIUpgrade(Upgrade_type* upgr)
{
    UpdateAllUpgrades();
    UIUpgrade* uiupgr = FindUIUpgrade(upgr);
    if (uiupgr)
    {
        uiupgr->OnClick();
        return true;
    }
    return false;
}

void CUIInventoryUpgradeWnd::AskUsing(LPCSTR text, LPCSTR upgrade_name)
{
    VERIFY(m_inv_item);
    VERIFY(upgrade_name);
    VERIFY(m_pParentWnd);

    UpdateAllUpgrades();

    m_cur_upgrade_id = upgrade_name;

    CUIActorMenu* parent_wnd = smart_cast<CUIActorMenu*>(m_pParentWnd);
    if (parent_wnd)
    {
        parent_wnd->CallMessageBoxYesNo(text);
    }
}

void CUIInventoryUpgradeWnd::OnMesBoxYes()
{
    if (m_inv_item && upgrades::install(*m_inv_item, m_cur_upgrade_id))
    {
        VERIFY(m_pParentWnd);
        CUIActorMenu* parent_wnd = smart_cast<CUIActorMenu*>(m_pParentWnd);
        if (parent_wnd)
        {
            //Alundaio: tell script that item has been upgraded
            luabind::functor<void> funct;
            GEnv.ScriptEngine->functor("inventory_upgrades.effect_upgrade_item", funct);
            if (funct)
            {
                CGameObject* GO = m_inv_item->cast_game_object();
                funct(GO->lua_game_object(), m_cur_upgrade_id);
            }
            //-Alundaio
            parent_wnd->UpdateActor();
            parent_wnd->SeparateUpgradeItem();
        }
    }
    UpdateAllUpgrades();
}

void CUIInventoryUpgradeWnd::HighlightHierarchy(Upgrade_type& upgrade)
{
    UpdateAllUpgrades();
    if (!m_current_scheme)
        return;
    for (Upgrade_type* before : m_graph->path_to(upgrade))
    {
        if (UIUpgrade* cell = FindUIUpgrade(before))
            cell->set_highlight(true);
    }
}

void CUIInventoryUpgradeWnd::ResetHighlight()
{
    UpdateAllUpgrades();
    if (!m_current_scheme)
        return;
    for (UIUpgrade* cell : m_current_scheme->cells)
        cell->set_highlight(false);
}

void CUIInventoryUpgradeWnd::set_info_cur_upgrade(Upgrade_type* upgrade)
{
    UIUpgrade* uiu = FindUIUpgrade(upgrade);
    if (uiu)
    {
        if (Device.dwTimeContinual < uiu->FocusReceiveTime() + (m_item_info ? m_item_info->delay : 0))
        {
            upgrade = nullptr; // visible = false
        }
    }
    else
    {
        upgrade = nullptr;
    }

    CUIActorMenu* parent_wnd = smart_cast<CUIActorMenu*>(m_pParentWnd);
    if (parent_wnd)
    {
        if (parent_wnd->SetInfoCurUpgrade(upgrade, m_inv_item))
        {
            UpdateAllUpgrades();
        }
    }
}

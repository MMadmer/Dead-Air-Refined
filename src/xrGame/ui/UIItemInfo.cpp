#include "pch_script.h"
#include "UIItemInfo.h"
#include "xrUICore/Static/UIStatic.h"
#include "UIXmlInit.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "inventory_item.h"
#include "UIInventoryUtilities.h"
#include "PhysicsShellHolder.h"
#include "UIWpnParams.h"
#include "ui_af_params.h"
#include "UIInvUpgradeProperty.h"
#include "UIOutfitInfo.h"
#include "UIBoosterInfo.h"
#include "Weapon.h"
#include "CustomOutfit.h"
#include "ActorHelmet.h"
#include "eatable_item.h"
#include "UICellItem.h"
#include "xrGame/game_type.h"
#include "UIHelper.h"

#include <bit>

extern const LPCSTR g_inventory_upgrade_xml;

#define INV_GRID_WIDTH2 40.0f
#define INV_GRID_HEIGHT2 40.0f

namespace
{
xr_string BuildItemDescription(CInventoryItem& item)
{
    xr_string description = item.ItemDescription().c_str();
    if (!IsGameTypeSingle())
        return description;

    const CWeapon* weapon = item.cast_weapon();
    if (!weapon)
        return description;

    description += StringTable().translate("st_condition_type").c_str();
    // Only what the original lists as a fault: the chamber and magazine state bits are this
    // build's own and the stock strings for them are placeholders.
    const u32 condition_type = weapon->GetConditionType() & kWeaponDisplayableFaultMask;
    if (!condition_type)
        description += StringTable().translate("st_condition_type_0").c_str();

    for (u32 condition_bits = condition_type; condition_bits; condition_bits &= condition_bits - 1)
    {
        const u32 bit = std::countr_zero(condition_bits);
        string64 condition_type_id;
        xr_sprintf(condition_type_id, "st_condition_type_%u", bit + 1);
        description += StringTable().translate(condition_type_id).c_str();
    }

    // Fouling before it becomes a fault, so a cleaning is a decision and not a surprise.
    const float fouling = weapon->GetFoulingRatio();
    if (fouling >= 0.5f)
    {
        description += StringTable()
                           .translate(fouling >= 0.85f ? "st_da_x64_fouling_heavy" : "st_da_x64_fouling_light")
                           .c_str();
    }
    return description;
}
}

CUIItemInfo::CUIItemInfo() : CUIWindow(CUIItemInfo::GetDebugType())
{
    UIItemImageSize.set(0.0f, 0.0f);

    UICost = nullptr;
    UITradeTip = nullptr;
    UIWeight = nullptr;
    UIItemImage = nullptr;
    UIDesc = nullptr;
    UIConditionWnd = nullptr;
    UIWpnParams = nullptr;
    UIProperties = nullptr;
    UIOutfitInfo = nullptr;
    UIBoosterInfo = nullptr;
    UIArtefactParams = nullptr;
    UIName = nullptr;
    UIBackground = nullptr;
    m_pInvItem = nullptr;
    m_inv_item_id = u16(-1);
    m_b_FitToHeight = false;
    m_complex_desc = false;
}

CUIItemInfo::~CUIItemInfo()
{
    xr_delete(UIConditionWnd);
    xr_delete(UIWpnParams);
    xr_delete(UIArtefactParams);
    xr_delete(UIProperties);
    xr_delete(UIOutfitInfo);
    xr_delete(UIBoosterInfo);
}

bool CUIItemInfo::InitItemInfo(cpcstr xml_name)
{
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name);

    if (uiXml.GetNodesNum(uiXml.GetRoot(), nullptr, false) == 0)
        return false;

    if (uiXml.NavigateToNode("main_frame", 0))
    {
        Frect wnd_rect;
        wnd_rect.x1 = uiXml.ReadAttribFlt("main_frame", 0, "x", 0);
        wnd_rect.y1 = uiXml.ReadAttribFlt("main_frame", 0, "y", 0);

        wnd_rect.x2 = uiXml.ReadAttribFlt("main_frame", 0, "width", 0);
        wnd_rect.y2 = uiXml.ReadAttribFlt("main_frame", 0, "height", 0);
        wnd_rect.x2 += wnd_rect.x1;
        wnd_rect.y2 += wnd_rect.y1;
        inherited::SetWndRect(wnd_rect);

        delay = uiXml.ReadAttribInt("main_frame", 0, "delay", 500);
    }
    UIBackground = UIHelper::CreateFrameWindow(uiXml, "background_frame", this, false);

    UIName = UIHelper::CreateStatic(uiXml, "static_name", this, false);
    if (UIName)
        m_complex_desc = (uiXml.ReadAttribInt("static_name", 0, "complex_desc", 0) == 1);

    UIWeight = UIHelper::CreateStatic(uiXml, "static_weight", this, false);
    UICost = UIHelper::CreateStatic(uiXml, "static_cost", this, false);
    UITradeTip = UIHelper::CreateStatic(uiXml, "static_no_trade", this, false);

    const bool descr_list         = !!uiXml.NavigateToNode("descr_list", 0);
    const bool condition_progress = !!uiXml.NavigateToNode("condition_progress", 0);

    if (descr_list || condition_progress)
    {
        UIConditionWnd = xr_new<CUIConditionParams>();
        if (!UIConditionWnd->InitFromXml(uiXml))
            xr_delete(UIConditionWnd);
        else if (condition_progress) // SOC
        {
            UIConditionWnd->SetWndRect(GetWndRect()); // don't like but meh
            AttachChild(UIConditionWnd);
        }
    }

    if (descr_list)
    {
        UIWpnParams = xr_new<CUIWpnParams>();
        if (!UIWpnParams->InitFromXml(uiXml))
            xr_delete(UIWpnParams);

        UIArtefactParams = xr_new<CUIArtefactParams>();
        if (!UIArtefactParams->InitFromXml(uiXml))
            xr_delete(UIArtefactParams);

        UIBoosterInfo = xr_new<CUIBoosterInfo>();
        if (!UIBoosterInfo->InitFromXml(uiXml))
            xr_delete(UIBoosterInfo);

        // UIDesc_line						= xr_new<CUIStatic>("Description line");
        // AttachChild						(UIDesc_line);
        // UIDesc_line->SetAutoDelete		(true);
        // xml_init.InitStatic				(uiXml, "description_line", 0, UIDesc_line);

        if (ai().get_alife()) // (-designer)
        {
            UIProperties = xr_new<UIInvUpgPropertiesWnd>();
            if (!UIProperties->init_from_xml("actor_menu_item.xml"))
                xr_delete(UIProperties);
        }

        UIDesc = xr_new<CUIScrollView>();
        AttachChild(UIDesc);
        UIDesc->SetAutoDelete(true);
        m_desc_info.bShowDescrText = !!uiXml.ReadAttribInt("descr_list", 0, "only_text_info", 1);
        m_b_FitToHeight = !!uiXml.ReadAttribInt("descr_list", 0, "fit_to_height", 0);
        CUIXmlInit::InitScrollView(uiXml, "descr_list", 0, UIDesc);
        CUIXmlInit::InitFont(uiXml, "descr_list:font", 0, m_desc_info.uDescClr, m_desc_info.pDescFont);
    }

    if (uiXml.NavigateToNode("image_static", 0))
    {
        UIItemImage = xr_new<CUIStatic>("Item Image");
        AttachChild(UIItemImage);
        UIItemImage->SetAutoDelete(true);
        CUIXmlInit::InitStatic(uiXml, "image_static", 0, UIItemImage);
        UIItemImage->TextureOn();

        UIItemImage->TextureOff();
        UIItemImageSize.set(UIItemImage->GetWidth(), UIItemImage->GetHeight());
    }
    if (uiXml.NavigateToNode("outfit_info", 0))
    {
        UIOutfitInfo = xr_new<CUIOutfitInfo>();
        UIOutfitInfo->InitFromXml(uiXml);
    }

    CUIXmlInit::InitAutoStaticGroup(uiXml, "auto", 0, this);
    return true;
}

// Shown for as long as its window is, which is longer than the item it describes is
// guaranteed to live. A trade window is open while scripts run: a task that ends takes its
// items back, and the panel went on reading the one it was given - a read through freed
// memory, at the far end of the child-update walk. The check never dereferences the
// pointer it is checking: it asks the level for the id and compares what comes back.
void CUIItemInfo::Update()
{
    if (m_pInvItem)
    {
        IGameObject* alive = (m_inv_item_id != u16(-1)) ? Level().Objects.net_Find(m_inv_item_id) : nullptr;
        if (!alive || smart_cast<CInventoryItem*>(alive) != m_pInvItem)
        {
            m_pInvItem = nullptr;
            m_inv_item_id = u16(-1);
            Enable(false);
        }
    }

    inherited::Update();
}

void CUIItemInfo::InitItemInfo(Fvector2 pos, Fvector2 size, LPCSTR xml_name)
{
    inherited::SetWndPos(pos);
    inherited::SetWndSize(size);
    InitItemInfo(xml_name);
}

void CUIItemInfo::InitItem(CUICellItem* pCellItem, CInventoryItem* pCompareItem, u32 item_price, LPCSTR trade_tip)
{
    if (!pCellItem)
    {
        m_pInvItem = nullptr;
        m_inv_item_id = u16(-1);
        Enable(false);
        return;
    }

    PIItem pInvItem = static_cast<PIItem>(pCellItem->m_pData);

    m_pInvItem = pInvItem;
    m_inv_item_id = m_pInvItem ? m_pInvItem->object().ID() : u16(-1);
    Enable(nullptr != m_pInvItem);
    if (!m_pInvItem)
        return;

    const bool soc_style = IsChild(UIConditionWnd);

    Fvector2 pos{};
    string256 str;
    if (UIName)
    {
        UIName->SetText(pInvItem->NameItem());
        if (!soc_style)
            UIName->AdjustHeightToText();
        pos.y = UIName->GetWndPos().y + UIName->GetHeight() + 4.0f;
    }
    if (UIWeight)
    {
        float weight = pInvItem->Weight();

        shared_str kg_str = "kg";
        StringTable().translate("st_kg", kg_str);

        if (!fis_zero(weight))
        {
            if (/*CWeaponAmmo* ammo =*/ smart_cast<CWeaponAmmo*>(pInvItem))
            {
                // its helper item, m_boxCur is zero, so recalculate via CInventoryItem::Weight()
                weight = pInvItem->CInventoryItem::Weight();
                for (u32 j = 0; j < pCellItem->ChildsCount(); ++j)
                {
                    PIItem jitem = (PIItem)pCellItem->Child(j)->m_pData;
                    weight += jitem->CInventoryItem::Weight();
                }
            }
        }

        xr_sprintf(str, "%3.2f %s", weight, kg_str.c_str());
        UIWeight->SetText(str);

        pos.x = UIWeight->GetWndPos().x;
        if (m_complex_desc)
        {
            UIWeight->SetWndPos(pos);
        }
    }
    if (UICost && IsGameTypeSingle())
    {
        if (item_price == u32(-1))
            UICost->Show(false);
        else
        {
            xr_sprintf(str, "%d %s", item_price, StringTable().GetCurrency().c_str());
            // will be overwritten in multiplayer
            UICost->SetText(str);
            pos.x = UICost->GetWndPos().x;
            if (m_complex_desc)
            {
                UICost->SetWndPos(pos);
            }
            UICost->Show(true);
        }
    }
    if (UITradeTip && IsGameTypeSingle())
    {
        pos.y = UITradeTip->GetWndPos().y;
        if (UIWeight && m_complex_desc)
        {
            pos.y = UIWeight->GetWndPos().y + UIWeight->GetHeight() + 4.0f;
        }

        if (!trade_tip)
            UITradeTip->Show(false);
        else
        {
            UITradeTip->SetText(StringTable().translate(trade_tip).c_str());
            UITradeTip->AdjustHeightToText();
            if (!soc_style || m_complex_desc)
                UITradeTip->SetWndPos(pos);
            UITradeTip->Show(true);
        }
    }
    if (UIDesc)
    {
        pos = UIDesc->GetWndPos();
        if (UIWeight)
            pos.y = UIWeight->GetWndPos().y + UIWeight->GetHeight() + 4.0f;

        if (UITradeTip && trade_tip)
            pos.y = UITradeTip->GetWndPos().y + UITradeTip->GetHeight() + 4.0f;

        if (!soc_style || m_complex_desc)
            UIDesc->SetWndPos(pos);
        UIDesc->Clear();
        VERIFY(0 == UIDesc->GetSize());

        CUIStatic* descr{};
        if (m_desc_info.bShowDescrText)
        {
            descr = xr_new<CUIStatic>("Description");
            descr->SetTextColor(m_desc_info.uDescClr);
            descr->SetFont(m_desc_info.pDescFont);
            descr->SetWidth(UIDesc->GetDesiredChildWidth());
            descr->SetTextComplexMode(true);
            const xr_string description = BuildItemDescription(*pInvItem);
            descr->SetText(description.c_str());
            descr->AdjustHeightToText();
            UIDesc->AddWindow(descr, !soc_style);
        }
        bool has_specific_info = TryAddWpnInfo(*pInvItem, pCompareItem);
        has_specific_info |= TryAddArtefactInfo(*pInvItem);
        has_specific_info |= TryAddOutfitInfo(*pInvItem, pCompareItem);
        if (!has_specific_info)
            TryAddConditionInfo(*pInvItem, pCompareItem);
        TryAddUpgradeInfo(*pInvItem);
        TryAddBoosterInfo(*pInvItem);

        if (descr && soc_style)
        {
            UIDesc->RemoveWindow(descr);
            UIDesc->AddWindow(descr, true);
        }

        if (m_b_FitToHeight)
        {
            UIDesc->SetWndSize(Fvector2().set(UIDesc->GetWndSize().x, UIDesc->GetPadSize().y));
            Fvector2 new_size;
            new_size.x = GetWndSize().x;
            new_size.y = UIDesc->GetWndPos().y + UIDesc->GetWndSize().y + 20.0f;
            new_size.x = _max(105.0f, new_size.x);
            new_size.y = _max(105.0f, new_size.y);

            SetWndSize(new_size);
            if (UIBackground)
                UIBackground->SetWndSize(new_size);
        }

        UIDesc->ScrollToBegin();
    }
    if (UIItemImage)
    {
        // Загружаем картинку
        UIItemImage->SetShader(InventoryUtilities::GetItemIconsShader(pInvItem->m_section_id));

        Irect item_grid_rect = pInvItem->GetInvGridRect();
        Frect texture_rect;
        texture_rect.lt.set(item_grid_rect.x1 * INV_GRID_WIDTH, item_grid_rect.y1 * INV_GRID_HEIGHT);
        texture_rect.rb.set(item_grid_rect.x2 * INV_GRID_WIDTH, item_grid_rect.y2 * INV_GRID_HEIGHT);
        texture_rect.rb.add(texture_rect.lt);
        UIItemImage->GetUIStaticItem().SetTextureRect(texture_rect);
        UIItemImage->TextureOn();
        UIItemImage->SetStretchTexture(true);

        Fvector2 v_r =
        {
            item_grid_rect.x2 * (soc_style ? INV_GRID_WIDTH : INV_GRID_WIDTH2),
            item_grid_rect.y2 * (soc_style ? INV_GRID_HEIGHT : INV_GRID_HEIGHT2)
        };
        v_r.x *= UI().get_current_kx();

        UIItemImage->GetUIStaticItem().SetSize(v_r);
        if (soc_style)
            v_r.min(UIItemImageSize);
        UIItemImage->SetWidth(v_r.x);
        UIItemImage->SetHeight(v_r.y);
    }
}

void CUIItemInfo::TryAddConditionInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem)
{
    if (!UIConditionWnd)
        return;

    if (pInvItem.IsUsingCondition())
    {
        UIConditionWnd->SetInfo(pCompareItem, pInvItem);
        if (!IsChild(UIConditionWnd))
            UIDesc->AddWindow(UIConditionWnd, false);
    }
}

bool CUIItemInfo::TryAddWpnInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem)
{
    if (!UIWpnParams)
        return false;

    if (UIWpnParams->Check(pInvItem.object().cNameSect()))
    {
        UIWpnParams->SetInfo(pCompareItem, pInvItem);
        UIDesc->AddWindow(UIWpnParams, false);
        return true;
    }

    return false;
}

bool CUIItemInfo::TryAddArtefactInfo(CInventoryItem& pInvItem)
{
    if (!UIArtefactParams)
        return false;

    if (pInvItem.object().cast_artefact() && UIArtefactParams->Check(pInvItem.object().cNameSect()))
    {
        UIArtefactParams->SetInfo(pInvItem);
        UIDesc->AddWindow(UIArtefactParams, false);
        return true;
    }

    return false;
}

bool CUIItemInfo::TryAddOutfitInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem)
{
    if (!UIOutfitInfo)
        return false;

    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&pInvItem);
    CHelmet* helmet = smart_cast<CHelmet*>(&pInvItem);
    if (outfit)
    {
        CCustomOutfit* comp_outfit = smart_cast<CCustomOutfit*>(pCompareItem);
        UIOutfitInfo->UpdateInfo(outfit, comp_outfit);
        UIDesc->AddWindow(UIOutfitInfo, false);
        return true;
    }
    if (helmet)
    {
        CHelmet* comp_helmet = smart_cast<CHelmet*>(pCompareItem);
        UIOutfitInfo->UpdateInfo(helmet, comp_helmet);
        UIDesc->AddWindow(UIOutfitInfo, false);
        return true;
    }

    return false;
}

void CUIItemInfo::TryAddUpgradeInfo(CInventoryItem& pInvItem)
{
    if (pInvItem.upgardes().size() && UIProperties)
    {
        UIProperties->set_item_info(pInvItem);
        UIDesc->AddWindow(UIProperties, false);
    }
}

void CUIItemInfo::TryAddBoosterInfo(CInventoryItem& pInvItem)
{
    if (!UIBoosterInfo)
        return;

    CEatableItem* food = smart_cast<CEatableItem*>(&pInvItem);
    if (food)
    {
        UIBoosterInfo->SetInfo(pInvItem.object().cNameSect());
        UIDesc->AddWindow(UIBoosterInfo, false);
    }
}

void CUIItemInfo::Draw()
{
    if (m_pInvItem)
        inherited::Draw();
}

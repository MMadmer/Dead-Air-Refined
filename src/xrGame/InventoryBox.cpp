#include "pch_script.h"
#include "InventoryBox.h"
#include "Level.h"
#include "Actor.h"
#include "game_object_space.h"

#include "xrScriptEngine/script_callback_ex.h"
#include "script_game_object.h"
#include "ui/UIActorMenu.h"
#include "GameUI.h"
#include "inventory_item.h"

CInventoryBox::CInventoryBox() : m_inventory(*this)
{
    m_inventory.SetSlotsUseful(false);
    m_in_use = false;
    m_can_take = true;
    m_closed = false;
}

CInventoryBox::~CInventoryBox() {}
void CInventoryBox::OnEvent(NET_Packet& P, u16 type)
{
    inherited::OnEvent(P, type);

    switch (type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        u16 id;
        P.r_u16(id);
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
        CInventoryItem* item = smart_cast<CInventoryItem*>(object);
        if (!item)
        {
            Msg("! Inventory box [%u] rejected invalid item [%u]", ID(), id);
            break;
        }

        object->H_SetParent(this);
        if (item->m_pInventory != &m_inventory)
            m_inventory.Take(object, true, false);
    }
    break;

    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        u16 id;
        P.r_u16(id);
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
        if (!object)
        {
            Msg("! Inventory box [%u] released unavailable item [%u]", ID(), id);
            break;
        }

        const bool just_before_destroy = !P.r_eof() && P.r_u8();
        const bool dont_create_shell = (type == GE_TRADE_SELL) || just_before_destroy;

        if (!m_inventory.DropItem(object, just_before_destroy, dont_create_shell))
            object->H_SetParent(nullptr, dont_create_shell);

        if (m_in_use)
            Actor()->callback(GameObject::eInvBoxItemTake)(lua_game_object(), object->lua_game_object());
    }
    break;
    };
}

void CInventoryBox::net_Destroy()
{
    m_inventory.Clear();
    inherited::net_Destroy();
}

#include "xrServerEntities/xrServer_Objects_ALife.h"
bool CInventoryBox::net_Spawn(CSE_Abstract* DC)
{
    inherited::net_Spawn(DC);
    setVisible(TRUE);
    setEnabled(TRUE);
    set_tip_text("inventory_box_use");

    CSE_ALifeInventoryBox* pSE_box = smart_cast<CSE_ALifeInventoryBox*>(DC);
    if (pSE_box)
    {
        m_can_take = pSE_box->m_can_take;
        m_closed = pSE_box->m_closed;
        set_tip_text(pSE_box->m_tip_text.c_str());
    }

    return TRUE;
}

void CInventoryBox::net_Relcase(IGameObject* O)
{
    m_inventory.net_Relcase(O);
    inherited::net_Relcase(O);
}
void CInventoryBox::AddAvailableItems(TIItemContainer& items_container) const
{
    items_container.insert(items_container.end(), Items().begin(), Items().end());
}

void CInventoryBox::set_can_take(bool status)
{
    m_can_take = status;
    SE_update_status();
}

void CInventoryBox::set_closed(bool status, LPCSTR reason)
{
    m_closed = status;

    if (reason && xr_strlen(reason))
    {
        set_tip_text(reason);
    }
    else
    {
        set_tip_text("inventory_box_use");
    }
    SE_update_status();
}

void CInventoryBox::SE_update_status()
{
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_INV_BOX_STATUS, ID());
    P.w_u8((m_can_take) ? 1 : 0);
    P.w_u8((m_closed) ? 1 : 0);
    P.w_stringZ(tip_text());
    CGameObject::u_EventSend(P);
}

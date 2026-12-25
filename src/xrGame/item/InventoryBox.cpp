#include "pch_script.h"
#include "item/InventoryBox.h"
#include "object/Interaction.h"
#include "object/Level.h"
#include "xrEngine/game_object_space.h"

#include "xrScriptEngine/script_callback_ex.h"
#include "object/script_game_object.h"
#include "item/inventory_item.h"
#include "base/game_event.h"
#include "object/IPlayer.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "object/entity_alive.h"

CInventoryBox::CInventoryBox() : m_inventory(*this)
{
    m_inventory.SetSlotsUseful(false);
    m_in_use = false;
    m_can_take = true;
    m_closed = false;
}

CInventoryBox::~CInventoryBox() {}
void CInventoryBox::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);

    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        const u16 id = event.as<GameEvent::Object>().id;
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
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
        if (!object)
        {
            Msg("! Inventory box [%u] released unavailable item [%u]", ID(), id);
            break;
        }

        const bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;

        if (!m_inventory.DropItem(object, just_before_destroy, dont_create_shell))
            object->H_SetParent(nullptr, dont_create_shell);

        if (m_in_use)
            if (const auto& listener = the_player()->body().callback(GameObject::eInvBoxItemTake))
                listener(lua_game_object(), object->lua_game_object());
    }
    break;
    };
}

void CInventoryBox::net_Destroy()
{
    m_inventory.Clear();
    inherited::net_Destroy();
}

#include "alife/xrServer_Objects_ALife.h"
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

Interaction CInventoryBox::own_interaction(IPlayer& /*player*/) { return {Interaction::Kind::Box}; }

void CInventoryBox::SE_update_status()
{
    Level().Post({ GE_INV_BOX_STATUS, ID(), GameEvent::BoxStatus{ m_can_take, m_closed, tip_text() } });
}

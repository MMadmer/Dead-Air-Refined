#pragma once
#include "item/inventory_holder.h"
#include "base/inventory_space.h"
#include "item/Inventory.h"
#include "object/GameObject.h"
#include "item/item_list.h"

class IPlayer;

class CActor;
class CSE_Abstract;
struct GameEvent;
struct Interaction;

class CInventoryBox : public CGameObject, public IInventoryHolder
{
    using inherited = CGameObject;

protected:
    // Everything lies in the ruck, in the order it was put in.
    CInventory m_inventory;

    bool m_in_use;
    bool m_can_take;
    bool m_closed;

public:
    CInventoryBox();
    ~CInventoryBox() override;

    void OnEvent(const GameEvent& event) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void AddAvailableItems(TIItemContainer& items_container) const;
    const TIItemContainer& Items() const { return m_inventory.m_all.items(); }
    IC bool IsEmpty() const { return Items().empty(); }

    CGameObject& holder_object() override { return *this; }
    float MaxCarryWeight() const override { return m_inventory.GetMaxWeight(); }
    bool UnlimitedWeight() const override { return true; }

    IC void set_in_use(bool status) { m_in_use = status; }
    IC bool in_use() const { return m_in_use; }
    void set_can_take(bool status);
    IC bool can_take() const { return m_can_take; }
    void set_closed(bool status, LPCSTR reason);
    IC bool closed() const { return m_closed; }
protected:
    // Its words are always said by whoever closes and opens it.
    [[nodiscard]] Interaction own_interaction(IPlayer& player) override;
    void SE_update_status();
};

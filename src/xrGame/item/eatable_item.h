#pragma once

#include "item/inventory_item.h"

class CSE_Abstract;

class CPhysicItem;
class CEntityAlive;

class CEatableItem : public CInventoryItem
{
private:
    using inherited = CInventoryItem;

protected:
    CPhysicItem* m_physic_item;

    u8 m_iMaxUses;
    u8 m_iRemainingUses;
    bool m_bRemoveAfterUse;
    float m_fWeightFull;
    float m_fWeightEmpty;

public:
    CEatableItem();
    ~CEatableItem() override;
    IFactoryObject* _construct() override;
    CEatableItem* cast_eatable_item() override { return this; }
    void Load(LPCSTR section) override;
    void load(IReader& packet) override;
    void save(NET_Packet& packet) override;
    bool Useful() const override;

    bool net_Spawn(CSE_Abstract* DC) override;

    void OnH_B_Independent(bool just_before_destroy) override;
    void OnH_A_Independent() override;
    virtual bool UseBy(CEntityAlive* npc);
    virtual bool Empty() const { return m_iRemainingUses == 0; }
    bool CanDelete() const { return m_bRemoveAfterUse == true; }
    virtual u8 GetMaxUses() const { return m_iMaxUses; }
    virtual u8 GetRemainingUses() const { return m_iRemainingUses; }
    void SetRemainingUses(u8 value)
    {
        if (value > m_iMaxUses)
            return;
        m_iRemainingUses = value;
        AmountChanged();
    }
    // The condition of a use_condition item is the share of uses left.
    void SyncUseCondition();
    float OwnWeight() const override;
};

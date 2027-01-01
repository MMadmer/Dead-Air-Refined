#pragma once

#include "alife/save_components.h"
#include "item/inventory_item.h"

class CSE_Abstract;

class CPhysicItem;
class CEntityAlive;

// How many uses an eatable has left: the entity of the base game has no field for it.
class UsesLeft final : public SaveComponents::State
{
public:
    UsesLeft(u8& left, const u8& most) : m_left(left), m_most(most) {}

    void save_state(SaveComponents::Writer& record) const override
    {
        if (m_left != m_most)
            record.write(m_left);
    }
    void load_state(SaveComponents::Reader& record, u16 /*version*/) override
    {
        const u8 left = record.read<u8>();
        if (record.good() && left <= m_most)
            m_left = left;
    }

private:
    u8& m_left;
    const u8& m_most;
};

class CEatableItem : public CInventoryItem
{
private:
    using inherited = CInventoryItem;

protected:
    CPhysicItem* m_physic_item;

    u8 m_iMaxUses;
    u8 m_iRemainingUses;
    bool m_bRemoveAfterUse;
    float m_fWeightEmpty;

private:
    UsesLeft m_kept_uses{m_iRemainingUses, m_iMaxUses};

    void ChangeUses(u8 left);
    // The condition of a use_condition item is the share of uses left.
    void SyncUseCondition();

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
    void net_Destroy() override;

    void OnH_B_Independent(bool just_before_destroy) override;
    void OnH_A_Independent() override;
    virtual bool UseBy(CEntityAlive* npc);
    virtual bool Empty() const { return m_iRemainingUses == 0; }
    bool CanDelete() const { return m_bRemoveAfterUse == true; }
    virtual u8 GetMaxUses() const { return m_iMaxUses; }
    virtual u8 GetRemainingUses() const { return m_iRemainingUses; }
    void SetRemainingUses(u8 value)
    {
        if (value <= m_iMaxUses)
            ChangeUses(value);
    }
    float OwnWeight() const override;
};

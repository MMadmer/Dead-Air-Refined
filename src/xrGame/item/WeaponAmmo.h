#pragma once
#include "base/ammo_def.h"
#include "item/inventory_item_object.h"
#include "item/inventory_item.h"

class CCartridge;
class CInventory;
class CSE_Abstract;

class CWeaponAmmo : public CInventoryItemObject
{
protected:
    using inherited = CInventoryItemObject;

public:
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override;
    void OnH_B_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void UpdateCL() override;

    void renderable_Parts(SceneParts& parts) override;

    CWeaponAmmo* cast_weapon_ammo() override { return this; }

    [[nodiscard]] bool  Useful() const override;
    [[nodiscard]] float OwnWeight() const override;
    [[nodiscard]] u32   OwnCost()   const override;

    bool Get(CCartridge& cartridge);

    u16 m_boxSize;
    u16 m_boxCurr;
    void SetRounds(u16 count)
    {
        m_boxCurr = count;
        AmountChanged();
    }

private:
    const AmmoDef* m_ammo_def{};

public:
    CInventoryItem* can_make_killing(const CInventory* inventory) const override;
};

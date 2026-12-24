///////////////////////////////////////////////////////////////
// GrenadeLauncher.h
// GrenadeLauncher - апгрейд оружия поствольный гранатомет
///////////////////////////////////////////////////////////////

#pragma once
#include "inventory_item_object.h"

class CGrenadeLauncher : public CInventoryItemObject
{
private:
    using inherited = CInventoryItemObject;

public:
    ~CGrenadeLauncher() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void OnH_A_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;

    void UpdateCL() override;
};

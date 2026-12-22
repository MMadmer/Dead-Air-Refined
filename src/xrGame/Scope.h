///////////////////////////////////////////////////////////////
// Scope.h
// Scope - апгрейд оружия снайперский прицел
///////////////////////////////////////////////////////////////

#pragma once

#include "inventory_item_object.h"

class CScope final : public CInventoryItemObject
{
protected:
    using inherited = CInventoryItemObject;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

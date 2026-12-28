// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Inventory.h"

ui::Inventory& ui::inventory()
{
    static Inventory made;
    return made;
}

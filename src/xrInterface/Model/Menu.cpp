// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Menu.h"

ui::Menu& ui::menu()
{
    static Menu made;
    return made;
}

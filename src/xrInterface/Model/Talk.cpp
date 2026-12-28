// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Talk.h"

ui::Talk& ui::talk()
{
    static Talk made;
    return made;
}

ui::Sleep& ui::sleep()
{
    static Sleep made;
    return made;
}

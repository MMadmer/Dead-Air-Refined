// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Wheel.h"

ui::Wheel& ui::wheel()
{
    static Wheel model;
    return model;
}

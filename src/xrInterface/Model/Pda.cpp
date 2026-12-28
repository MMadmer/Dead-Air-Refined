// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Pda.h"

ui::Pda& ui::pda()
{
    static Pda model;
    return model;
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Container.h"

ui::Container& ui::container()
{
    static Container model;
    return model;
}

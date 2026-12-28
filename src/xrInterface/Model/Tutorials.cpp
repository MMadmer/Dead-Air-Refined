// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Tutorials.h"

ui::Tutorials& ui::tutorials()
{
    static Tutorials model;
    return model;
}

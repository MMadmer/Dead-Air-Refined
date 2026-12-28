// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Options.h"

ui::Options& ui::options()
{
    static Options made;
    return made;
}

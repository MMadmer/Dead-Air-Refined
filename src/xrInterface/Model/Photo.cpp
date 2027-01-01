// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Photo.h"

namespace ui
{
Photo& photo()
{
    static Photo made;
    return made;
}
} // namespace ui

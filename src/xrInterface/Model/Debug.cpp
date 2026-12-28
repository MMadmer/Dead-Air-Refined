// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Debug.h"

namespace ui
{
Debug& debug()
{
    static Debug made;
    return made;
}
} // namespace ui

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

namespace Platform
{
// What the system sets off by the keys a game is played with: Sticky Keys by five presses of Shift, Filter Keys by a held
// one, Toggle Keys by a held Num Lock. Quiet, the shortcuts are off, and a feature the user has switched on stays on; what
// was not given back by the program's end is given back then. A system without such shortcuts has nothing to do.
void quiet_accessibility_shortcuts();
void restore_accessibility_shortcuts();
} // namespace Platform

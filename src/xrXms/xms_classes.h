// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What a manifest says of classes of its scripts: [classes]. Only read and checked here; the game puts them over its own
// (xrGame/run/module_classes.cpp). Contract: docs/dead-air/MODDING.md, "Classes of the scripts".

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

namespace XMS
{
// A line `name = <class of the engine>, <script>.<class>`: a server class a section names in `server_class`.
struct ModuleClass
{
    xr_string name;   // [a-z_][a-z0-9_]*
    xr_string below;  // the key `class` of whoever may have it
    xr_string script; // <script>.<class>
};

inline constexpr size_t MostClasses = 64; // of one module
inline constexpr size_t LongestClassName = 63;

// What is wrong with a line is told in the log with the module and the key, and the line is left out.
void ReadClassLine(xr_vector<ModuleClass>& classes, pcstr key, pcstr value, pcstr module);
} // namespace XMS

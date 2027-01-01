// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The keys of actions that are not there: of a module that is switched off or gone. They are written back to the settings of the
// player as they were read, so the module finds its keys again.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

class IWriter;

class KeptBindings
{
public:
    // A line `command action key`; `key` is null for one that takes the key away. False: no module's action has such a name.
    bool Keep(pcstr command, pcstr action, pcstr key);
    // The player has given the key to another action.
    void Forget(pcstr key);
    void Clear() { m_lines.clear(); }
    void Save(pcstr command, IWriter& file) const;

private:
    struct Line
    {
        xr_string command, action, key;
    };
    xr_vector<Line> m_lines;
};

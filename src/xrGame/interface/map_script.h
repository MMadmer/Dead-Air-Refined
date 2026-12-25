// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife/map_location.h"

// A map location in the hands of a script, which may keep it for as long as it likes: once the location is gone it
// answers like one that has nothing.
class CScriptMapLocation
{
public:
    explicit CScriptMapLocation(MapLocationId id) : m_id(id) {}

    MapLocationId Id() const { return m_id; }

private:
    MapLocationId m_id;

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// The map locations of the level for a script that makes itself a manager of them.
class CScriptMapManager
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

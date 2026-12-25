////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_smart_terrain_registry.h
//	Created 	: 20.09.2005
//  Modified 	: 20.09.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife smart terrain registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/alife_space.h"

class CSE_ALifeDynamicObject;
class CSE_ALifeSmartZone;

class CALifeSmartTerrainRegistry
{
public:
    using OBJECTS = xr_map<ALife::_OBJECT_ID, CSE_ALifeSmartZone*>;

protected:
    OBJECTS m_objects;

public:
    virtual ~CALifeSmartTerrainRegistry();
    void add(CSE_ALifeDynamicObject* object);
    void remove(CSE_ALifeDynamicObject* object);
    IC const OBJECTS& objects() const;
    IC CSE_ALifeSmartZone* object(const ALife::_OBJECT_ID& id) const;
};

#include "alife/alife_smart_terrain_registry_inline.h"

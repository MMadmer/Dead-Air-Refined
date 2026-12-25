////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_velocity_holder.h
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Stalker velocity holder
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_flat_map.h"

class CStalkerVelocityCollection;

class CStalkerVelocityHolder
{
public:
    using COLLECTION = CStalkerVelocityCollection;
    using COLLECTIONS = xr_flat_map<shared_str, COLLECTION*>;

private:
    COLLECTIONS m_collections;

public:
    ~CStalkerVelocityHolder();
    const COLLECTION& collection(const shared_str& section);
};

IC CStalkerVelocityHolder& stalker_velocity_holder();

extern CStalkerVelocityHolder* g_stalker_velocity_holder;

#include "creature/stalker_velocity_holder_inline.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data storage
////////////////////////////////////////////////////////////////////////////

#pragma once

class CStalkerAnimationData;
class IKinematicsAnimated;

class CStalkerAnimationDataStorage
{
public:
    using OBJECT = std::pair<IKinematicsAnimated*, CStalkerAnimationData*>;
    using OBJECTS = xr_vector<OBJECT>;

private:
    OBJECTS m_objects;

public:
    virtual ~CStalkerAnimationDataStorage();
    const CStalkerAnimationData* object(IKinematicsAnimated* skeleton_animated);
    void clear();
};

IC CStalkerAnimationDataStorage& stalker_animation_data_storage();

extern CStalkerAnimationDataStorage* g_stalker_animation_data_storage;

#include "creature/stalker_animation_data_storage_inline.h"

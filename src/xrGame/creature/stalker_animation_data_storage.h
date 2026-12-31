////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data storage
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Include/xrRender/animation_motion.h"

class CStalkerAnimationData;
class IKinematicsAnimated;

class CStalkerAnimationDataStorage
{
public:
    // The sets of motions are held here themselves: the model that brought them is let go of with its last owner.
    struct OBJECT
    {
        xr_vector<shared_motions> motions;
        CStalkerAnimationData* data{};
    };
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

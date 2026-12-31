////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data_storage.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data storage
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_data_storage.h"
#include "creature/stalker_animation_data.h"
#include "Common/object_broker.h"
#include "Include/xrRender/Kinematics.h"

CStalkerAnimationDataStorage* g_stalker_animation_data_storage = nullptr;

CStalkerAnimationDataStorage::~CStalkerAnimationDataStorage() { clear(); }
void CStalkerAnimationDataStorage::clear()
{
    while (!m_objects.empty())
    {
        xr_delete(m_objects.back().data);
        m_objects.pop_back();
    }
}

const CStalkerAnimationData* CStalkerAnimationDataStorage::object(IKinematicsAnimated* skeleton_animated)
{
    VERIFY(skeleton_animated);
    const auto same = [skeleton_animated](const OBJECT& object)
    {
        if (skeleton_animated->LL_MotionsSlotCount() != object.motions.size())
            return false;
        for (u16 i = 0; i < object.motions.size(); ++i)
        {
            if (!(skeleton_animated->LL_MotionsSlot(i) == object.motions[i]))
                return false;
        }
        return true;
    };
    if (const auto found = std::ranges::find_if(m_objects, same); found != m_objects.end())
        return found->data;

    OBJECT& added = m_objects.emplace_back();
    for (u16 i = 0; i < skeleton_animated->LL_MotionsSlotCount(); ++i)
        added.motions.push_back(skeleton_animated->LL_MotionsSlot(i));
    added.data = xr_new<CStalkerAnimationData>(skeleton_animated);
    return added.data;
}

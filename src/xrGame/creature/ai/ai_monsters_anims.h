////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_monsters_anims.h
//	Created 	: 23.05.2003
//  Modified 	: 23.05.2003
//	Author		: Serge Zhem
//	Description : Animation templates for all of the monsters
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/stalker_animation_names.h"

using ANIM_VECTOR = xr_vector<MotionID>;

class CAniVector
{
public:
    ANIM_VECTOR A;

    void Load(IKinematicsAnimated* tpKinematics, LPCSTR caBaseName);
};

// A member of StalkerMotionNames names the motions of a collection.
template <auto names>
class CAniFVector
{
public:
    ANIM_VECTOR A;

    IC void Load(IKinematicsAnimated* tpKinematics, LPCSTR caBaseName)
    {
        const auto& parts = (*g_stalker_motions).*names;
        A.clear();
        string256 S;
        A.resize(parts.size());
        for (size_t i = 0; i < parts.size(); ++i)
        {
            strconcat(sizeof(S), S, caBaseName, parts[i].c_str());
            A[i] = tpKinematics->ID_Cycle_Safe(S);
        }
    }
};

template <class TYPE_NAME, auto names>
class CAniCollection
{
public:
    xr_vector<TYPE_NAME> A;

    IC void Load(IKinematicsAnimated* tpKinematics, LPCSTR caBaseName)
    {
        const auto& parts = (*g_stalker_motions).*names;
        A.clear();
        string256 S;
        A.resize(parts.size());
        for (size_t i = 0; i < parts.size(); ++i)
            A[i].Load(tpKinematics, strconcat(sizeof(S), S, caBaseName, parts[i].c_str()));
    }
};

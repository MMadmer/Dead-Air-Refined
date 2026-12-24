////////////////////////////////////////////////////////////////////////////
//	Module 		: detail_path_manager_space.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Detail path manager space
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrNav/Path.h"

namespace DetailPathManager
{
enum EDetailPathType : u32
{
    eDetailPathTypeSmooth,
    eDetailPathTypeSmoothDodge,
    eDetailPathTypeSmoothCriteria,
};

using STravelPathPoint = Nav::PathPoint;
};

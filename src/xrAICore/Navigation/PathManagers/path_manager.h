////////////////////////////////////////////////////////////////////////////
//	Module 		: path_manager.h
//	Created 	: 21.03.2002
//  Modified 	: 03.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Path manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrAICore/Navigation/PathManagers/path_manager_generic.h"

template <typename _Graph, typename _DataStorage, typename _Parameters, typename _dist_type, typename _index_type,
    typename _iteration_type>
class CPathManager
    : public CPathManagerGeneric<_Graph, _DataStorage, _Parameters, _dist_type, _index_type, _iteration_type>
{
};

//		path manager parameters
#include "xrAICore/Navigation/PathManagers/path_manager_params.h"
#include "xrAICore/Navigation/PathManagers/path_manager_params_flooder.h"
#include "xrAICore/Navigation/PathManagers/path_manager_params_straight_line.h"
#include "xrAICore/Navigation/PathManagers/path_manager_params_nearest_vertex.h"

//		path manager specializations
#include "xrAICore/Navigation/PathManagers/path_manager_game.h"

#include "xrAICore/Navigation/PathManagers/path_manager_game_vertex.h"

#include "xrAICore/Navigation/PathManagers/path_manager_game_level.h"
#include "xrAICore/Navigation/PathManagers/path_manager_level.h"
#include "xrAICore/Navigation/PathManagers/path_manager_level_flooder.h"
#include "xrAICore/Navigation/PathManagers/path_manager_level_links.h"
#include "xrAICore/Navigation/PathManagers/path_manager_level_confined.h"

#include "xrAICore/Navigation/PathManagers/path_manager_level_nearest_vertex.h"
#include "xrAICore/Navigation/PathManagers/path_manager_solver.h"

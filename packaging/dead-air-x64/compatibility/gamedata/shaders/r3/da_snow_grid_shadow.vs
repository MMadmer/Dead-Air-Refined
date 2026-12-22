#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The near snow grid in the near sun cascade (da_snow.cpp): the surface da_snow_grid.vs draws, depth only, so
// the walls of a trail, a crater's rim and a drift's lee cast their shadows on the snow.
#define DA_SN_SHADOW 1
#include "da_snow_grid.vs"

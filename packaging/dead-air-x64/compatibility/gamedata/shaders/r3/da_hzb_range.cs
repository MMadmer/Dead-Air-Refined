#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pyramid of the finished depth the screen-space marches walk (da_march.h): the nearest and the farthest depth of each
// cell. The first-person hands stand in no ray's way: their pixels are neither.
#define DA_HZB_RANGE
#include "da_hzb_spd.cs"

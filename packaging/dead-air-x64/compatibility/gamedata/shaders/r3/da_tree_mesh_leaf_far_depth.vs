#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' SpeedTree models: the far levels' foliage (da_tree_mesh_leaf_vs.h, no flutter) in a shadow map depth-only, with no pixel
// shader: where a leaf spans too few of the map's texels for its alpha test to resolve anything (da_trees.cpp
// leaf_depth), its card is shrunk about its middle to the share of it the leaf's texture covers (the species' coverage
// of the square over the card's mean area in it), so the crown lets the same share of light through.

#define SHRUB_SHADOW
#define TREE_MESH_LEAF_FAR
#define TREE_MESH_LEAF_DEPTH
#include "da_tree_mesh_leaf_vs.h"

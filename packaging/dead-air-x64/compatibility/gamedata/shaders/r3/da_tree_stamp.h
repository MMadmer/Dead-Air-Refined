#pragma hlsl 2021
#ifndef DA_TREE_STAMP_H
#define DA_TREE_STAMP_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The plants' shadow pictures (docs/dead-air/TREES.md "Shadows as cards"), the numbers the engine (da_tree_stamps.h) and
// the shaders (da_tree_stamp.vs, da_tree_stamp.ps) share: one file, two compilers.
//
// A template has DA_STAMP_VIEWS pictures side by side in the atlas, DA_STAMP_ROW tiles of DA_STAMP_W by DA_STAMP_H texels
// a row. A tile is the template's mesh carried along the sun onto the upright plane through its trunk that faces the
// sun's side; a texel holds how far before (0) or behind (1) that plane the nearest of the mesh stands, over its reach
// both ways; 1 where nothing is.
#define DA_STAMP_VIEWS 16
#define DA_STAMP_W 64
#define DA_STAMP_H 128
#define DA_STAMP_ROW 32

#endif

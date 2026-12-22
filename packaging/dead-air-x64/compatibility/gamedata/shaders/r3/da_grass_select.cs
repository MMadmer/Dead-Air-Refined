#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Blade grass, the select kernel of the Vulkan renderer (da_grass_gen.cs, GRASS_PART 1): every lane of the frame's
// groups up to the early out; the lanes that pass it are listed for the evaluate kernel.

#define GRASS_PART	1
#include "da_grass_gen.cs"

#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A sheet of a model, posed by its bones or not, that returns light (da_retro_sheet.ps).

#include "common.h"
#include "skin.h"
#define DA_RETRO_SHEET_VERTEX
#include "da_retro_sheet.h"

#ifdef SKIN_NONE
v2p_retro_sheet main(float4 P : POSITION, float2 tc : TEXCOORD0) { return da_retro_sheet_vertex(float4(P.xyz, 1.0f), tc); }
#endif

#ifdef SKIN_0
v2p_retro_sheet main(v_model_skinned_0 I)
{
	const v_model v = skinning_0(I);
	return da_retro_sheet_vertex(v.P, v.tc);
}
#endif

#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A sheet of the level's geometry that returns light (da_retro_sheet.ps).

#include "common.h"
#define DA_RETRO_SHEET_VERTEX
#include "da_retro_sheet.h"

v2p_retro_sheet main(v_static I)
{
	return da_retro_sheet_vertex(I.P, unpack_tc_base(I.tc, I.T.w, I.B.w));
}

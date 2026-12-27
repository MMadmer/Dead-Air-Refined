#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A far model's impostor in a shadow map (da_impostor_card.h).

#define DA_DRAW_PLACE
#include "common.h"
#include "da_draw_record.h"
#include "da_impostor_card.h"

struct vf
{
	impostor_card	card;
	float4	hpos	: SV_Position;
};

vf	main	(v_impostor v, uint vertex_id : SV_VertexID, DA_DRAW_INPUT)
{
	da_draw_begin( DA_DRAW );
	vf o;
	o.card = impostor_corner(v, vertex_id, o.hpos);
	return o;
}
FXVS;

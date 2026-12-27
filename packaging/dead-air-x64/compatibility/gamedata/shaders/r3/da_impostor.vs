#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A far model's impostor in the G-buffer (da_impostor_card.h).

#include "common.h"
#include "da_draw_record.h"
#include "da_impostor_card.h"

struct vf
{
	impostor_card	card;
	nointerpolation float4	view_x		: TEXCOORD6;	// from the model to the view
	nointerpolation float4	view_y		: TEXCOORD7;
	nointerpolation float4	view_z		: TEXCOORD8;
	nointerpolation float4	hemi_pos	: TEXCOORD9;	// w how wet it is
	nointerpolation float4	hemi_neg	: TEXCOORD10;
	float4	hpos_cur					: TEXCOORD11;	// motion vector (da_velocity.h)
	float4	hpos_prev					: TEXCOORD12;
	float4	hpos						: SV_Position;
};

vf	main	(v_impostor v, uint vertex_id : SV_VertexID, DA_DRAW_INPUT)
{
	da_draw_begin( DA_DRAW );
	vf o;
	o.card = impostor_corner(v, vertex_id, o.hpos);
	o.view_x = m_WV[0];
	o.view_y = m_WV[1];
	o.view_z = m_WV[2];
	o.hemi_pos = float4(hemi_cube_pos_faces.xyz, L_material.z);
	o.hemi_neg = float4(hemi_cube_neg_faces.xyz, 0.0f);
	o.hpos_cur = mul(m_WVP_nojit, float4(o.card.at, 1.0f));
	o.hpos_prev = mul(m_WVP_prev, float4(o.card.at, 1.0f));
	return o;
}
FXVS;

#pragma hlsl 2021
#ifndef DA_MODEL_WET
#define DA_MODEL_WET	// the bind pose for the drops on a wet model (da_wet_model.h)
#endif
#include "common.h"
#include "skin.h"

// P_prev: the vertex skinned with the previous frame's bones (skin.h), for the motion vector; bind: as the model stores it.
v2p_flat _main( v_model I, float4 P_prev, float3 bind )
{
	// world-space  N
	float3 	N_w	= mul( m_W, I.N );

	// Eye-space pos/normal
	v2p_flat 		O;
	float3	Pe	= mul( m_WV, I.P );
	O.hpos 		= mul( m_WVP, I.P );
	O.hpos_cur	= mul( m_WVP_nojit, I.P );
	O.hpos_prev	= mul( m_WVP_prev, P_prev );
	O.bind		= bind;
	O.N 		= mul( (float3x3)m_WV, (float3)I.N );

	O.tcdh 		= float4( I.tc.xyyy	);
	
	//  Hemi cube lighting
	float3	Nw	= mul		((float3x3)m_W, (float3)I.N);
	float3  hc_pos	= (float3)hemi_cube_pos_faces;
	float3	hc_neg	= (float3)hemi_cube_neg_faces;
	float3  hc_mixed= select(Nw < 0, hc_neg, hc_pos);
	float	hemi_val= dot( hc_mixed, abs(Nw) );
	hemi_val	= saturate(hemi_val);

	O.position	= float4(Pe, 	hemi_val);		//Use L_material.x for old behaviour;

#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	O.tcdh.w	= L_material.y;							// (,,,dir-occlusion)
#endif

#ifdef USE_TDETAIL
	O.tcdbump	= O.tcdh*dt_params;					// dt tc
#endif

	return	O;
}

/////////////////////////////////////////////////////////////////////////
#ifdef 	SKIN_NONE
v2p_flat	main(v_model v) 		{ return _main(v, v.P, v.P.xyz); 	}
#endif

#ifdef 	SKIN_0
v2p_flat	main(v_model_skinned_0 v) 	{ return _main(skinning_0(v), skinning_prev_0(v), v.P.xyz); }
#endif

#ifdef	SKIN_1
v2p_flat	main(v_model_skinned_1 v) 	{ return _main(skinning_1(v), skinning_prev_1(v), v.P.xyz); }
#endif

#ifdef	SKIN_2
v2p_flat	main(v_model_skinned_2 v) 	{ return _main(skinning_2(v), skinning_prev_2(v), v.P.xyz); }
#endif

#ifdef	SKIN_3
v2p_flat	main(v_model_skinned_3 v) 	{ return _main(skinning_3(v), skinning_prev_3(v), v.P.xyz); }
#endif

#ifdef	SKIN_4
v2p_flat	main(v_model_skinned_4 v) 	{ return _main(skinning_4(v), skinning_prev_4(v), v.P.xyz); }
#endif

FXVS;

#pragma hlsl 2021
#define DA_DRAW_PLACE
#include "common.h"
#include "skin.h"
#include "da_draw_record.h"

//////////////////////////////////////////////////////////////////////////////////////////
// Vertex
v2p_shadow_direct _main( v_model I )
{
	v2p_shadow_direct	O;
	O.hpos 	= mul( m_WVP, I.P );
#ifndef USE_HWSMAP
	O.depth	= O.hpos.z;
#endif
	return	O;
}

/////////////////////////////////////////////////////////////////////////
#ifdef 	SKIN_NONE
v2p_shadow_direct 	main( v_model v, DA_DRAW_INPUT )
{
	da_draw_begin( DA_DRAW );
	return _main( v );
}
#endif

#ifdef 	SKIN_0
v2p_shadow_direct 	main( v_model_skinned_0 v, DA_DRAW_INPUT )
{
	da_draw_begin( DA_DRAW );
	return _main( skinning_0( v ) );
}
#endif

FXVS;

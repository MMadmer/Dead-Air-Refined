#pragma hlsl 2021
#ifndef        COMMON_H
#define        COMMON_H

#include "shared\common.h"

#include "common_defines.h"
#include "common_policies.h"
#include "common_iostructs.h"
#include "common_samplers.h"
#include "common_cbuffers.h"
#include "common_functions.h"
#include "shared\frame_constants.h"

uniform Texture2D 		s_dirt;
uniform Texture2D 		s_raindrops;
uniform Texture2D 		s_rainstreak;
uniform Texture2D 		s_rainscroll;

uniform float4		vibrance;
uniform float4		lumasharpen;
uniform float4		aberration;
uniform float4		lensdirt;
uniform float4		lenswater;

static const float4 temp = da_frame.temp;

#define USE_SUNMASK                		//- shader defined


// A model's draws of a pass go out together (da_draw_record.h): its pixel shader reads what is the pass's, L_material
// is the draw's.
#ifdef DA_MODEL_WET
cbuffer da_pass_material_table
{
	uniform float	da_pass_material;
}
#endif

#ifdef        USE_R2_STATIC_SUN
#  define xmaterial float(1.0h/4.h)
#elif defined(DA_MODEL_WET)
#  define xmaterial da_pass_material
#else
#  define xmaterial float(L_material.w)
#endif

#define FXPS technique _render{pass _code{PixelShader=compile ps_3_0 main();}}
#define FXVS technique _render{pass _code{VertexShader=compile vs_3_0 main();}}

#endif

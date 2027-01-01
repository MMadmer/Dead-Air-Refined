#pragma hlsl 2021
#include "common.h"
#include "tess.h"

HS_CONSTANT_DATA_OUTPUT PatchConstantsHS( 
    InputPatch<p_bumped, 3> ip,
    uint PatchID : SV_PrimitiveID )
{	
    HS_CONSTANT_DATA_OUTPUT Output;

	float3 P[3] = 
	{
		ip[0].position.xyz,
		ip[1].position.xyz,
		ip[2].position.xyz
	};
	ComputeTessFactor(P, Output.Edges, Output.Inside);
	
#ifdef TESS_PN
	float3 N[3] =
	{
		normalize(float3(ip[0].M1.z, ip[0].M2.z, ip[0].M3.z)),
		normalize(float3(ip[1].M1.z, ip[1].M2.z, ip[1].M3.z)),
		normalize(float3(ip[2].M1.z, ip[2].M2.z, ip[2].M3.z))
	};
	
	ComputePNPatch(P, N, Output.patch);
	
//Discard back facing patches
#	ifndef TESS_HM
	bool doDiscard = TurnedAway(P[0], N[0]) && TurnedAway(P[1], N[1]) && TurnedAway(P[2], N[2])
			&& TurnedAway(P[0] + P[1], Output.patch.f3N110) && TurnedAway(P[1] + P[2], Output.patch.f3N011)
			&& TurnedAway(P[2] + P[0], Output.patch.f3N101)
			&& (P[0].z>5) && (P[1].z>5) && (P[2].z>5);
			
	if (doDiscard)
		Output.Edges[0]= Output.Edges[1]=Output.Edges[2]=Output.Inside=-1;
#	endif
	
#endif

//	Data for interpolation in screen space
//	float w0 = mul(m_P, float4(ip[2].position.xyz, 1)).w;
//	float w1 = mul(m_P, float4(ip[1].position.xyz, 1)).w;
//	float w2 = mul(m_P, float4(ip[0].position.xyz, 1)).w;
	
//	Output.www = float3(w0, w1, w2);
	
    return Output;
}

[domain("tri")]
// Vulkan has no power-of-two partitioning: integer steps keep the factors whole as well.
[partitioning("integer")]
[outputtopology("triangle_ccw")]
[outputcontrolpoints(3)]
[patchconstantfunc("PatchConstantsHS")]
p_bumped main( InputPatch<p_bumped, 3> ip, 
                           uint i : SV_OutputControlPointID,
                           uint PatchID : SV_PrimitiveID )
{
    p_bumped ouput;

	ouput.tcdh	= ip[i].tcdh;
	ouput.position	= ip[i].position;
	ouput.M1		= ip[i].M1;
	ouput.M2		= ip[i].M2;
	ouput.M3		= ip[i].M3;
#ifdef USE_TDETAIL
	ouput.tcdbump	= ip[i].tcdbump;
#endif
#ifdef USE_LM_HEMI
	ouput.lmh		= ip[i].lmh;
#endif
	ouput.hpos_cur	= ip[i].hpos_cur;
	ouput.hpos_prev	= ip[i].hpos_prev;
#ifdef DA_MODEL_WET
	ouput.bind		= ip[i].bind;
#endif
	
    return ouput;
}



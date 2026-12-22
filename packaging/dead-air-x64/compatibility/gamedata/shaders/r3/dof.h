#pragma hlsl 2021
#ifndef	DOF_H_INCLUDED
#define	DOF_H_INCLUDED

#ifndef	USE_DOF

float3	dof(float3 image, float2 center, float centerDepth)
{
	return	image;
}


float calculate_dof_factor(float2 center)
{
	return 0;
}

#else	//	USE_DOF

// x - near y - focus z - far w - sky distance
float4	dof_params;
float4	dof_kernel;	// x,y - resolution pre-scaled z - kernel size w - scope DOF radius

float DOFFactor(float depth, float2 reciprocalRange)
{
	float distanceToFocus = depth - dof_params.y;
	float2 blur = saturate(distanceToFocus * reciprocalRange);
	float combinedBlur = blur.x + blur.y;
	return combinedBlur * combinedBlur;
}

float ScopeDOFFactor(float2 center)
{
	float2 scopeOffset = center - float2(0.5f, 0.5f);
	scopeOffset.x *= pos_decompression_params2.x / pos_decompression_params2.y;
	return saturate(dot(scopeOffset, scopeOffset) * dof_kernel.w * dof_kernel.w);
}

float CombinedDOFFactor(float depth, float2 reciprocalRange, float2 center)
{
	float depthFactor = DOFFactor(depth, reciprocalRange);
	if (dof_kernel.w <= 0.f)
		return depthFactor;

	return max(depthFactor, ScopeDOFFactor(center));
}

float calculate_dof_factor(float2 center)
{
	#ifndef USE_MSAA
	   float 	depth		= s_position.Sample( smp_nofilter, center).z;
	#else
	   float 	depth		= s_position.Load( int3( center * pos_decompression_params2.xy ,0),0 ).z;
	#endif

	if (depth <= EPSDEPTH)	depth = dof_params.w;

	float2 reciprocalRange = rcp(float2(dof_params.z - dof_params.y, dof_params.x - dof_params.y));
	float factor = CombinedDOFFactor(depth, reciprocalRange, center);

	return factor;
}

float3	dof(float3 image, float2 center, float centerDepth)
{
	if (centerDepth <= EPSDEPTH)
		centerDepth = dof_params.w;

	float2 reciprocalRange = rcp(float2(dof_params.z - dof_params.y, dof_params.x - dof_params.y));
	float	blur 		= CombinedDOFFactor(centerDepth, reciprocalRange, center);
	// Kernel in PIXELS, not in 1024x768-relative UV: both dof.h consumers declare screen_res
	// before including this header (zw = 1/w, 1/h). Matches the old look at 1024x768 exactly and
	// stops the bokeh from growing with resolution.
	float2 	scale 	= screen_res.zw * .5f * (dof_kernel.z * blur);
	float2 	o  [12];
		o[0]	= float2(-0.326212f , -0.405810f)*scale;
		o[1] 	= float2(-0.840144f , -0.073580f)*scale;
		o[2] 	= float2(-0.695914f ,  0.457137f)*scale;
		o[3] 	= float2(-0.203345f ,  0.620716f)*scale;
		o[4] 	= float2( 0.962340f , -0.194983f)*scale;
		o[5] 	= float2( 0.473434f , -0.480026f)*scale;
		o[6] 	= float2( 0.519456f ,  0.767022f)*scale;
		o[7] 	= float2( 0.185461f , -0.893124f)*scale;
		o[8] 	= float2( 0.507431f ,  0.064425f)*scale;
		o[9] 	= float2( 0.896420f ,  0.412458f)*scale;
		o[10] 	= float2(-0.321940f , -0.932615f)*scale;
		o[11] 	= float2(-0.791559f , -0.597710f)*scale;

	float3	sum 	= image;
	float 	contrib	= 1.h;

	[unroll] for (int i=0; i<12; i++)
	{
		float2 	tap 		= center + o[i];
		float3	tap_color	= s_image.Sample( smp_nofilter, tap ).rgb;
#ifndef USE_MSAA
      float 	tap_depth 	= s_position.Sample( smp_nofilter, tap).z;
#else
      float 	tap_depth 	= s_position.Load( int3( tap* pos_decompression_params2.xy,0),0).z;
#endif
		[flatten] if (tap_depth <= EPSDEPTH)	tap_depth = dof_params.w;
		float 	tap_contrib	= CombinedDOFFactor(tap_depth, reciprocalRange, tap);


		sum 		+= tap_color	* tap_contrib;
		contrib		+= tap_contrib;
	}

	return sum * rcp(contrib);
}

#endif	//	USE_DOF

#endif	//	DOF_H_INCLUDED

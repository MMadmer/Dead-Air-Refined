#pragma hlsl 2021
#ifndef	common_policies_h_included
#define	common_policies_h_included

//	The argument lists of the original game's shaders: a mod's copy of one names them. The G-buffer has one sample a pixel.
#ifndef	ISAMPLE
#define ISAMPLE 0
#endif

#define	GLD_P( _tc, _pos2d, _iSample ) _tc, _pos2d, _iSample
#define	CS_P( _P, _N, _tc0, _tcJ, _pos2d, _iSample ) _P, _N, _tc0, _tcJ, _pos2d

#endif	//	common_policies_h_included
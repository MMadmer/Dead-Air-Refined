#pragma hlsl 2021
// XMS UI shapes: a corner of a shape's rectangle (dxUIRender's ShapeVertex).
#include "common.h"
#include "xms_ui_shape_io.h"
#include "shared\frame_constants.h"

static const float4 screen_res = da_frame.screen_res; // the size in pixels, one over it

struct v_shape
{
	float4 P : POSITIONT;
	float4 Fill : COLOR0;
	float4 Line : COLOR1;
	// the corner relative to the centre, half the size
	float4 At : TEXCOORD0;
	float2 Corner : TEXCOORD1;
	float4 Mode : TEXCOORD2;
};

xms_ui_shape main(v_shape I)
{
	xms_ui_shape O;
	// half a pixel and the screen, as stub_notransform_t
	float2 at = (I.P.xy + 0.5) * screen_res.zw * 2.0 - 1.0;
	O.HPos = float4(at.x, -at.y, I.P.zw);
	O.At = I.At.xy;
	O.Half = I.At.zw;
	O.Corner = I.Corner;
	O.Mode = I.Mode;
	O.Fill = I.Fill.bgra;
	O.Line = I.Line.bgra;
	return O;
}

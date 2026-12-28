// What xms_ui_shape.vs hands to xms_ui_shape.ps: one shape, the same at its four corners but for the place.
#ifndef XMS_UI_SHAPE_IO_H
#define XMS_UI_SHAPE_IO_H

struct xms_ui_shape
{
	// the pixel's position relative to the shape's centre, in screen pixels
	float2 At : TEXCOORD0;
	nointerpolation float2 Half : TEXCOORD1;
	// the corner radius, the border (a glyph's stroke) width - screen pixels
	nointerpolation float2 Corner : TEXCOORD2;
	// kind (0 box, 1 star, 2 search, 3 check, 4 cross, 5 chevron, 6 gas mask, 7.. pictograms of
	// xms_ui_glyphs.h); y: a star's filled fraction, a gas mask's badge (0 none, 1 done, 2 failed) or a
	// box's segment period in pixels (0 = whole); z: the width of the edge's fade in pixels (1 = crisp);
	// w: the badge's scale or the empty part of a box's segment, in pixels; 105 and after: xms_ui_materials.h
	nointerpolation float4 Mode : TEXCOORD3;
	nointerpolation float4 Fill : COLOR0;
	// the border colour; the empty part of a star
	nointerpolation float4 Line : COLOR1;
	float4 HPos : SV_Position;
};

#endif

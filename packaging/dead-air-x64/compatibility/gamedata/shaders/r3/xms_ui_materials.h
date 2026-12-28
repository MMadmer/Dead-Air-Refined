// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows are made of (SUIShapeStyle::Kind, Glass and after it): scratched glass, rubbed steel, a perforated
// sheet, the marks sprayed and stencilled on them. Shapes are computed; only the wear is read, from one tile
// (tools/graphics/make_ui_material_tile.py) whose channels are measurements. Lengths are pixels of a screen of 1080
// lines, so a scratch is as wide on every screen; what repeats (a mesh, a raster, ticks) steps by whole pixels.
#ifndef XMS_UI_MATERIALS_H
#define XMS_UI_MATERIALS_H

#include "shared\frame_constants.h"

// one pixel of the screen in those of 1080 lines
static const float ui_pixel = 1080.0 * da_frame.screen_res.w;
// what rubbed places and scratches look like, whatever the paint is
static const float3 UI_BARE = float3(0.839, 0.827, 0.797);

struct ui_piece
{
	float2 at; // from the left upper corner
	float2 size;
	float edge; // the distance to the nearest edge
	float4 fill;
	float4 line_color;
	float border;
	float grain;
	float depth;
	float soot;
};

float ui_step(float a, float b, float x)
{
	float t = saturate((x - a) / (b - a));
	return t * t * (3.0 - 2.0 * t);
}

float ui_bell(float x, float middle, float width)
{
	float t = (x - middle) / width;
	return exp(-t * t);
}

// 1 where x is below `limit`, faded over one pixel
float ui_below(float x, float limit) { return saturate((limit - x) / ui_pixel + 0.5); }

float4 ui_wear(float2 at, float density)
{
	return s_base.SampleLevel(smp_base, at * density / 512.0, log2(max(density * ui_pixel, 1.0)));
}
float ui_deviation(float channel) { return (channel - 0.5) * 6.0; }

// Colours are premultiplied from here on: grime and shade make a see-through pane denser.
float4 ui_darken(float4 c, float by) { return lerp(c, float4(0.0, 0.0, 0.0, 1.0), saturate(by)); }
float4 ui_rub(float4 c, float by) { return lerp(c, float4(UI_BARE, 1.0), saturate(by)); }

// The shade the edges cast inside, as a blur of `reach` around them; `down` moves it.
float ui_shade(float2 at, float2 size, float reach, float down)
{
	float4 from = float4(at.x, at.y - down, size.x - at.x, size.y - at.y + down);
	float4 lit = 1.0 / (1.0 + exp(-3.4 * from / max(reach, 0.01)));
	return 1.0 - lit.x * lit.y * lit.z * lit.w;
}

// Lines of a raster over a portrait or a device's glass, four pixels of 1080 lines each.
float ui_raster(float2 at)
{
	float period = max(round(4.0 / ui_pixel), 2.0);
	float row = frac(at.y / ui_pixel / period) * 4.0;
	return row < 1.0 ? 0.34 : row < 2.0 ? 0.14 : 0.0;
}

float4 ui_grime(float4 c, ui_piece i, float grain)
{
	float4 near = ui_wear(i.at, 1.0);
	float broad = ui_wear(i.at + 131.0, 0.37).g;
	return ui_rub(ui_darken(c, 0.25 * (near.g + broad) * grain), 0.5 * near.r * grain);
}

float4 ui_glass(float4 c, ui_piece i)
{
	float reach = i.depth > 0.0 ? i.depth : clamp(min(i.size.x, i.size.y) * 0.22, 14.0, 90.0);
	return ui_darken(ui_grime(c, i, i.grain), ui_shade(i.at, i.size, reach, 0.0) * (i.soot < 0.0 ? 0.85 : i.soot));
}

float4 ui_well(float4 c, ui_piece i)
{
	float reach = i.depth > 0.0 ? i.depth : 12.0;
	return ui_darken(ui_grime(c, i, 0.6 * i.grain), ui_shade(i.at, i.size, reach, 3.0) * (i.soot < 0.0 ? 0.9 : i.soot));
}

float4 ui_plate(float4 c, ui_piece i)
{
	float2 wear = float2(ui_deviation(ui_wear(i.at, 0.35).a), ui_deviation(ui_wear(i.at + 57.0, 1.7).a));
	float light = 0.05 * max(wear.x, 0.0) + 0.03 * max(wear.y, 0.0) + 0.16 * ui_bell(i.edge, 1.4, 0.8) * ui_step(-0.8, 1.3, wear.x);
	float dark = 0.16 * max(-wear.x, 0.0) + 0.08 * max(-wear.y, 0.0) + 0.7 * ui_below(i.edge, 1.0);
	// four rivets hold a large one
	if (min(i.size.x, i.size.y) >= 88.0)
	{
		float2 rivet = min(i.at, i.size - i.at) - 7.5;
		float2 lit = float2(i.at.x < i.size.x * 0.5 ? 0.7 : -0.7, i.at.y < i.size.y * 0.5 ? 0.7 : -0.7);
		dark += 0.55 * ui_bell(length(rivet), 2.6, 0.8);
		light += 0.20 * ui_bell(length(rivet + lit), 0.0, 1.2);
	}
	return ui_rub(ui_darken(c, dark * i.grain), light * i.grain);
}

float4 ui_slab(float4 c, ui_piece i, bool pressed)
{
	float streak = ui_deviation(ui_wear(i.at, 1.0).b);
	float broad = ui_deviation(ui_wear(i.at + 211.0, 0.25).a);
	float pit = ui_deviation(ui_wear(i.at + 83.0, 1.6).a);
	float light = 0.07 * max(streak, 0.0) + 0.05 * max(broad, 0.0) + 0.15 * ui_step(2.2, 3.0, -pit);
	float dark = 0.11 * max(-streak, 0.0) + 0.08 * max(-broad, 0.0) + 0.45 * ui_step(2.2, 3.0, pit);
	float shape_light = 0.0, shape_dark;
	if (pressed)
	{
		light *= 0.5;
		shape_dark = 0.30 + 0.5 * exp(-i.at.y / 3.0) + 0.5 * ui_shade(i.at, i.size, 10.0, 4.0);
	}
	else
	{
		// the upper edge catches the light, more of it on pale paint
		float paint = dot(c.rgb, 0.3333);
		shape_light = (0.24 + 0.30 * paint) * ui_bell(i.at.y, 1.6, 0.9) * (0.45 + 0.55 * ui_step(-1.0, 1.0, broad));
		shape_dark = 0.45 * ui_step(i.size.y - 5.0, i.size.y - 0.5, i.at.y) + 0.12 * ui_step(i.size.y * 0.35, i.size.y, i.at.y);
	}
	shape_dark += 0.80 * ui_below(i.edge, 1.0) + 0.20 * exp(-i.edge / 2.2);
	return ui_rub(ui_darken(c, dark * i.grain + shape_dark), light * i.grain + shape_light);
}

// How the steel of a post and of a thin bar goes from its lit edge to the shadow under it: light, dark.
static const float2 UI_POST[12] = {float2(0.04, 0.55), float2(0.24, 0.0), float2(0.10, 0.0), float2(0.02, 0.06), float2(0.0, 0.16),
	float2(0.0, 0.24), float2(0.0, 0.26), float2(0.0, 0.20), float2(0.02, 0.10), float2(0.06, 0.0), float2(0.17, 0.0), float2(0.0, 0.60)};
static const float2 UI_BAR[8] = {float2(0.08, 0.35), float2(0.24, 0.0), float2(0.08, 0.0), float2(0.03, 0.04), float2(0.03, 0.04),
	float2(0.05, 0.0), float2(0.12, 0.0), float2(0.0, 0.50)};

float4 ui_rail(float4 c, ui_piece i)
{
	bool upright = i.size.y > i.size.x;
	float2 at = upright ? i.at.yx : i.at;
	float2 size = upright ? i.size.yx : i.size;
	bool thin = size.y < 11.0;
	float across = saturate(at.y / size.y);
	float2 steel = thin ? UI_BAR[min(int(across * 8.0), 7)] : UI_POST[min(int(across * 12.0), 11)];
	float grain = ui_deviation(ui_wear(at, 1.0).b);
	float wear = ui_deviation(ui_wear(at + 37.0, 0.5).a);
	float light = steel.x * (0.55 + 0.45 * ui_step(-1.0, 1.0, wear)) + (0.03 * max(grain, 0.0) + 0.03 * ui_step(0.3, 1.6, wear)) * i.grain;
	float dark = 0.10 + steel.y + (0.15 * max(-grain, 0.0) + 0.5 * ui_step(1.5, 2.3, -wear)) * i.grain;
	// the threaded collars where it meets a post
	float end = min(at.x, size.x - at.x);
	if (i.depth > 0.0 && end < i.depth)
	{
		float turn = frac((end + at.y * 0.35) / 5.0) * 5.0;
		light = 0.26 * ui_bell(turn, 1.5, 0.8);
		dark = 0.62 * ui_bell(turn, 3.7, 1.0) + 0.45 * ui_below(min(at.y, size.y - at.y), 1.0);
	}
	return ui_rub(ui_darken(c, dark), light);
}

float4 ui_net(float4 c, ui_piece i)
{
	float period = max(round(6.0 / ui_pixel), 4.0);
	float2 q = frac(i.at / ui_pixel / period) * 6.0;
	float2 off = abs(q - 2.5);
	float hole = max(off.x, off.y);
	float dark = hole < 0.5 ? 0.64 : hole < 1.5 ? 0.44 : 0.0;
	float light = q.y >= 4.0 && q.y < 5.0 && off.x < 1.5 ? 0.08 : q.x >= 4.0 && q.x < 5.0 && off.y < 1.5 ? 0.04 : 0.0;
	c = ui_grime(ui_rub(ui_darken(c, dark), light), i, 0.5 * i.grain);
	float reach = i.depth > 0.0 ? i.depth : 22.0;
	return ui_darken(c, ui_shade(i.at, i.size, reach, 0.0) * (i.soot < 0.0 ? 0.8 : i.soot));
}

// The line sprayed through a stencil: a stroke with gaps where the paint did not take, a dotted one inside it. `edge` is how
// far inside the contour, `run` how far along it.
float ui_sprayed(float edge, float run, float2 at, float2 size)
{
	float gaps = ui_deviation(ui_wear(float2(run, dot(size, 0.37)), 0.45).a);
	float rough = ui_deviation(ui_wear(at, 1.2).a);
	float fade = max(ui_pixel, 0.7) * 0.5;
	float stroke = (1.0 - ui_step(-fade, fade, abs(edge - 2.2 + 0.22 * rough) - 1.15)) * ui_step(-1.35, -1.0, gaps + 0.35 * rough);
	float dots = (1.0 - ui_step(-fade, fade, abs(edge - 6.6 + 0.2 * rough) - 0.45)) * ui_step(0.35, 0.8, 0.55 * rough - gaps);
	return max(stroke, 0.8 * dots);
}

float ui_stencil(ui_piece i)
{
	if (i.edge > 9.0)
		return 0.0;
	bool level = min(i.at.y, i.size.y - i.at.y) < min(i.at.x, i.size.x - i.at.x);
	float run = level ? i.at.x + (i.at.y > i.size.y * 0.5 ? 977.0 : 0.0) : i.at.y + (i.at.x > i.size.x * 0.5 ? 2144.0 : 411.0);
	return ui_sprayed(i.edge, run, i.at, i.size);
}

// How much of a strip is left by its torn edges; `sides`: 1 the left, 2 the right, 4 the upper, 8 the lower.
float ui_torn(ui_piece i, float sides)
{
	int which = int(sides + 0.5);
	float left = 1.0;
	float4 from = float4(i.at.x, i.size.x - i.at.x, i.at.y, i.size.y - i.at.y);
	[unroll] for (int side = 0; side < 4; ++side)
	{
		if ((which & (1 << side)) == 0)
			continue;
		float run = side < 2 ? i.at.y : i.at.x;
		float2 bite = float2(ui_wear(float2(run, 40.0 + 90.0 * side), 0.35).a, ui_wear(float2(run, 70.0 + 90.0 * side), 1.7).a);
		left *= ui_step(-0.6, 0.6, from[side] - 9.0 - 2.6 * ui_deviation(bite.x) - 1.2 * ui_deviation(bite.y));
	}
	return left;
}

// Pixels of the screen from here: the grid and the ticks are laid on them.
float ui_crosses(float2 p, float2 size, float2 cells)
{
	float2 cell = size / max(cells, 1.0);
	float thick = max(round(1.0 / ui_pixel), 1.0);
	float2 from = p - round(round(p / cell) * cell);
	float2 along = abs(from - thick * 0.5);
	float arm = 4.0 / ui_pixel;
	bool level = from.y >= 0.0 && from.y < thick && along.x < arm;
	bool upright = from.x >= 0.0 && from.x < thick && along.y < arm;
	return level || upright ? 1.0 : 0.0;
}

float4 ui_ticks(float2 p, float2 size, float tick, float gap, float from, float to, float every, float4 lit, float4 other)
{
	// an upright scale grows from its foot
	if (size.y > size.x)
	{
		p = float2(size.y - p.y, p.x);
		size = size.yx;
	}
	float period = tick + gap;
	float count = max(floor((size.x + gap) / period), 1.0);
	float n = floor(p.x / period);
	if (n < 0.0 || n >= count || p.x - n * period > tick || p.y < 0.0 || p.y > size.y)
		return 0.0;
	// the high ones: the first of every so many, as on a ruler, or the last when the number is negative, to count by
	if (every != 0.0 && fmod(n + (every > 0.0 ? 0.5 : 1.5), abs(every)) > 1.0 && p.y < size.y * 0.28)
		return 0.0;
	// a share that is not nothing shows at least one tick
	float last = to > 0.0 ? max(round(count * to), 1.0) : 0.0;
	return n >= round(count * from) && n < last ? lit : other;
}

static const float UI_TURN = 6.2831853;

// The angle from `middle` (0 up, clockwise), to both sides of it.
float ui_aside(float2 p, float middle) { return (frac((atan2(p.x, -p.y) - middle) / UI_TURN + 0.5) - 0.5) * UI_TURN; }

// The steel of a ring between two spokes, `across` it from its outer edge; the collars stand at the spokes.
float4 ui_ring(float4 steel, float share, float run, float across, float width)
{
	ui_piece i = (ui_piece)0;
	i.at = float2(share * run, across);
	i.size = float2(run, width);
	i.grain = 1.0;
	i.depth = 10.0;
	return ui_rail(steel, i);
}

// The wheel: a pane of glass in a ring of steel, cut by spokes round a hub of perforated sheet.
float4 ui_wheel(float2 p, float outer, float hub, float ring, float spoke, float places, float4 fill, float4 steel)
{
	p *= ui_pixel;
	float r = length(p);
	float inside = ui_below(r, outer);
	if (inside <= 0.0)
		return 0.0;
	float share = frac(atan2(p.x, -p.y) / UI_TURN * places + 0.5);
	float part = UI_TURN / places;
	float inner_ring = ring * 0.86;

	ui_piece i = (ui_piece)0;
	i.at = p + outer;
	i.size = 2.0 * outer;
	i.edge = outer - r;
	i.grain = 1.0;
	// as in ui_material: a see-through pane keeps its wear
	float held = saturate(fill.a * 2.0);
	float4 c = float4(fill.rgb * fill.a, fill.a) / max(held, 0.001);
	if (r < hub)
		c = ui_darken(ui_net(c, i), 0.9 / (1.0 + exp(3.4 * (hub - inner_ring - r) / 60.0)));
	else
		c = ui_darken(ui_grime(c, i, 1.0), 0.8 / (1.0 + exp(3.4 * (outer - ring - r) / 70.0)));
	c *= held;

	steel = float4(steel.rgb, 1.0) * steel.a;
	// a spoke lies in the middle between two places
	float across = sin((share < 0.5 ? share : share - 1.0) * part) * r;
	if (r > hub && abs(across) < spoke)
	{
		ui_piece bar = i;
		bar.at = float2(r - hub, clamp(across + spoke * 0.5, 0.0, spoke));
		bar.size = float2(outer - hub, spoke);
		c = lerp(c, ui_rail(steel, bar), ui_below(abs(across), spoke * 0.5));
	}
	c = lerp(c, ui_ring(steel, share, part * hub, clamp(hub - r, 0.0, inner_ring), inner_ring), ui_below(r, hub) * ui_below(hub - r, inner_ring));
	c = lerp(c, ui_ring(steel, share, part * outer, clamp(outer - r, 0.0, ring), ring), ui_below(outer - r, ring));
	return c * inside;
}

// The contour of a sector: xms_ui_shape.ps draws its fill by the same measures.
float ui_sector_frame(float2 p, float outer, float middle, float wide, float thick, float space)
{
	float r = length(p);
	float half_wide = min(wide * 0.5, 1.5707);
	float aside = ui_aside(p, middle);
	float side = r * sin(half_wide - abs(aside)) - space * 0.5;
	float2 band = float2(outer - r, r - outer + thick);
	float edge = min(side, min(band.x, band.y)) * ui_pixel;
	if (edge < 0.0 || edge > 9.0)
		return 0.0;
	float run = side < min(band.x, band.y) ? r * ui_pixel + (aside > 0.0 ? 2144.0 : 411.0) : aside * r * ui_pixel + (band.x < band.y ? 977.0 : 0.0);
	return ui_sprayed(edge, run, (p + outer) * ui_pixel, 2.0 * outer * ui_pixel);
}

float ui_rim_ticks(float2 p, float outer, float pitch, float height, float middle, float bare, float wide)
{
	float r = length(p);
	float aside = abs(ui_aside(p, middle));
	if (r > outer + 0.5 || r < outer - height - 0.5 || aside < bare || aside > wide * 0.5)
		return 0.0;
	float along = (aside - bare) * (outer - height * 0.5);
	float tick = max(pitch * 0.45, 1.0);
	return saturate(tick * 0.5 - abs(along - (floor(along / pitch) + 0.5) * pitch) + 0.5) * saturate(outer - r + 0.5) * saturate(r - outer + height + 0.5);
}

// A ring of ticks that goes out clockwise from the top: `share` of it is left.
float4 ui_dial(float2 p, float outer, float pitch, float height, float share, float4 lit, float4 other)
{
	float r = length(p);
	float count = max(round(UI_TURN * outer / max(pitch, 1.0)), 1.0);
	float at = frac(atan2(p.x, -p.y) / UI_TURN) * count;
	float n = min(floor(at), count - 1.0);
	float off = abs(at - n - 0.5) * UI_TURN * r / count;
	float seen = saturate(max(pitch * 0.25, 0.5) - off + 0.5) * saturate(outer - r + 0.5) * saturate(r - outer + height + 0.5);
	// a share that is not nothing shows at least one tick
	float left = share > 0.0 ? max(round(count * share), 1.0) : 0.0;
	return (n >= count - left ? lit : other) * seen;
}

// The kinds from 105, in the order of SUIShapeStyle::Kind. The answer is premultiplied.
float4 ui_material(int kind, float2 p, float2 half_size, float2 corner, float4 mode, float4 fill, float4 line_color)
{
	float2 size = 2.0 * half_size;
	float2 from = p + half_size;
	if (kind == 117)
		return ui_ticks(from, size, corner.x, corner.y, mode.y, mode.w, mode.z, float4(fill.rgb * fill.a, fill.a),
			float4(line_color.rgb * line_color.a, line_color.a));
	if (kind == 116)
		return float4(fill.rgb * fill.a, fill.a) * ui_crosses(from, size, mode.yw);
	if (kind >= 118)
	{
		float outer = min(half_size.x, half_size.y);
		if (kind == 118)
			return ui_wheel(p, outer * ui_pixel, corner.x * ui_pixel, corner.y * ui_pixel, mode.z * ui_pixel, mode.y, fill, line_color);
		if (kind == 121)
			return ui_dial(p, outer, corner.x, corner.y, mode.y, float4(fill.rgb * fill.a, fill.a), float4(line_color.rgb * line_color.a, line_color.a));
		return float4(fill.rgb * fill.a, fill.a) * (kind == 119 ? ui_sector_frame(p, outer, mode.y, mode.w, corner.y, corner.x) :
			ui_rim_ticks(p, outer, corner.x, corner.y, mode.y, mode.z, mode.w));
	}

	ui_piece i;
	i.at = from * ui_pixel;
	i.size = size * ui_pixel;
	i.edge = min(min(i.at.x, i.size.x - i.at.x), min(i.at.y, i.size.y - i.at.y));
	i.fill = fill;
	i.line_color = line_color;
	i.border = corner.y * ui_pixel;
	i.grain = mode.y;
	i.depth = mode.z * ui_pixel;
	i.soot = mode.w;

	if (kind == 114)
		return float4(fill.rgb * fill.a, fill.a) * ui_stencil(i);
	if (kind == 115)
		return float4(fill.rgb * fill.a, fill.a) * ui_torn(i, mode.y);

	if (kind == 113)
	{
		float shade = ui_shade(i.at, i.size, i.depth > 0.0 ? i.depth : 26.0, 0.0) * (i.soot < 0.0 ? 0.75 : i.soot);
		float a = 1.0 - (1.0 - ui_raster(i.at) * i.grain) * (1.0 - shade) * (1.0 - ui_below(i.edge, 2.0));
		return float4(fill.rgb, 1.0) * a * fill.a;
	}

	// a pane that fades out takes its wear with it, a see-through one keeps it
	// the steel frame round a pane, all of it one shape: the posts stand through, the bars lie between them
	float frame = corner.x * ui_pixel;
	if (frame > 0.0 && kind < 110 || frame > 0.0 && kind > 110)
	{
		if (i.edge < frame)
		{
			ui_piece steel = i;
			bool upright = min(i.at.x, i.size.x - i.at.x) < frame;
			steel.at = upright ? float2(i.at.x < frame ? i.at.x : i.at.x - i.size.x + frame, i.at.y) :
				float2(i.at.x, i.at.y < frame ? i.at.y : i.at.y - i.size.y + frame);
			steel.size = upright ? float2(frame, i.size.y) : float2(i.size.x, frame);
			steel.depth = 0.0;
			return ui_rail(float4(line_color.rgb, 1.0), steel) * line_color.a;
		}
		i.at -= frame;
		i.size -= 2.0 * frame;
		i.edge -= frame;
	}

	float held = saturate(fill.a * 2.0);
	float4 c = float4(fill.rgb * fill.a, fill.a) / max(held, 0.001);
	switch (kind)
	{
	case 105: c = ui_glass(c, i); break;
	case 106: c = ui_well(c, i); break;
	case 107: c = ui_plate(c, i); break;
	case 108:
	case 109: c = ui_slab(c, i, kind == 109); break;
	case 110: c = ui_rail(c, i); break;
	case 111: c = ui_net(c, i); break;
	default: // 112, the glass of a device
		c = ui_darken(ui_grime(c, i, 0.5 * i.grain), 0.35 * ui_raster(i.at) * i.grain);
		c = ui_darken(c, ui_shade(i.at, i.size, i.depth > 0.0 ? i.depth : 60.0, 0.0) * (i.soot < 0.0 ? 0.6 : i.soot));
		break;
	}
	if (corner.y > 0.0 && frame <= 0.0)
		c = lerp(c, float4(line_color.rgb, 1.0), ui_below(i.edge, i.border) * line_color.a);
	return c * held;
}

#endif

#pragma hlsl 2021
// XMS UI pictograms (UIShapeStyle.h, Kind::Trefoil and after): solid shapes from signed distances,
// in units of the glyph's half size with y up. Every function returns the distance to its outline,
// negative inside; xms_ui_shape.ps turns it into coverage at the screen's own resolution.
#ifndef XMS_UI_GLYPHS_H
#define XMS_UI_GLYPHS_H

float g_circle(float2 q, float2 c, float r) { return length(q - c) - r; }

float g_box(float2 q, float2 c, float2 b, float r)
{
	float2 d = abs(q - c) - b + r;
	return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
}

float g_seg(float2 q, float2 a, float2 b)
{
	float2 pa = q - a;
	float2 ba = b - a;
	float h = saturate(dot(pa, ba) / dot(ba, ba));
	return length(pa - ba * h);
}

float g_cap(float2 q, float2 a, float2 b, float r) { return g_seg(q, a, b) - r; }

float g_ellipse(float2 q, float2 c, float2 r)
{
	float2 p = q - c;
	float k0 = length(p / r);
	float k1 = length(p / (r * r));
	return k0 * (k0 - 1.0) / max(k1, 1e-5);
}

float g_smin(float a, float b, float k)
{
	float h = saturate(0.5 + 0.5 * (b - a) / k);
	return lerp(b, a, h) - k * h * (1.0 - h);
}

float g_mod(float a, float b) { return a - b * floor(a / b); }

float2 g_rot(float2 q, float a)
{
	float c = cos(a);
	float s = sin(a);
	return float2(c * q.x + s * q.y, -s * q.x + c * q.y);
}

// Inigo Quilez's polygon: the first n points of v, in order
float g_poly(float2 q, float2 v[6], int n)
{
	float d = dot(q - v[0], q - v[0]);
	float s = 1.0;
	int j = n - 1;
	[unroll] for (int i = 0; i < 6; ++i)
	{
		if (i < n)
		{
			float2 e = v[j] - v[i];
			float2 w = q - v[i];
			float2 b = w - e * saturate(dot(w, e) / dot(e, e));
			d = min(d, dot(b, b));
			bool3 c = bool3(q.y >= v[i].y, q.y < v[j].y, e.x * w.y > e.y * w.x);
			if (all(c) || all(!c))
				s = -s;
			j = i;
		}
	}
	return s * sqrt(d);
}

float g_tri(float2 q, float2 a, float2 b, float2 c)
{
	float2 v[6] = { a, b, c, c, c, c };
	return g_poly(q, v, 3);
}

float g_quad(float2 q, float2 a, float2 b, float2 c, float2 d)
{
	float2 v[6] = { a, b, c, d, d, d };
	return g_poly(q, v, 4);
}

// the band r0..r1 within `half_angle` of the direction `angle`
float g_ring_sector(float2 q, float r0, float r1, float angle, float half_angle)
{
	float r = length(q);
	float a = g_mod(atan2(q.y, q.x) - angle + 3.14159265, 6.2831853) - 3.14159265;
	float band = max(r0 - r, r - r1);
	float edge = r * sin(clamp(abs(a) - half_angle, -1.5707963, 1.5707963));
	return max(band, edge);
}

// -------------------------------------------------------------------------------------------------

float g_trefoil(float2 q)
{
	float d = g_circle(q, 0.0, 0.17);
	[unroll] for (int k = 0; k < 3; ++k)
		d = min(d, g_ring_sector(q, 0.3, 0.92, -1.5707963 + k * 2.0943951, 0.5235988));
	return d;
}

float g_grid(float2 q)
{
	float2 a = abs(q);
	return g_box(a, float2(0.42, 0.42), float2(0.32, 0.32), 0.1);
}

float g_pistol(float2 q)
{
	float slide = g_box(q, float2(-0.05, 0.42), float2(0.85, 0.2), 0.05);
	float grip = g_quad(q, float2(0.3, 0.3), float2(0.8, 0.3), float2(0.68, -0.85), float2(0.22, -0.85)) - 0.04;
	float guard = max(max(g_circle(q, float2(0.06, 0.22), 0.3), -g_circle(q, float2(0.06, 0.22), 0.18)), q.y - 0.22);
	return min(min(slide, grip), guard);
}

float g_helmet(float2 q)
{
	float dome = max(g_ellipse(q, float2(0.0, -0.15), float2(0.78, 0.82)), -(q.y + 0.15));
	float brim = g_box(q, float2(0.0, -0.22), float2(0.95, 0.09), 0.05);
	return min(dome, brim);
}

float g_cutlery(float2 q)
{
	float d = g_cap(q, float2(-0.42, -0.85), float2(-0.42, 0.05), 0.08);
	d = min(d, g_box(q, float2(-0.42, 0.12), float2(0.26, 0.12), 0.08));
	[unroll] for (int k = -1; k <= 1; ++k)
		d = min(d, g_cap(q, float2(-0.42 + 0.2 * k, 0.15), float2(-0.42 + 0.2 * k, 0.85), 0.055));
	d = min(d, g_cap(q, float2(0.42, -0.85), float2(0.42, -0.1), 0.09));
	float blade = max(max(g_ellipse(q, float2(0.32, 0.25), float2(0.24, 0.62)), q.x - 0.42), -(q.y + 0.1));
	return min(d, blade);
}

float g_medkit(float2 q)
{
	float body = g_box(q, float2(0.0, -0.05), float2(0.9, 0.72), 0.16);
	float handle = max(g_box(q, float2(0.0, 0.72), float2(0.36, 0.2), 0.08), -g_box(q, float2(0.0, 0.72), float2(0.22, 0.09), 0.0));
	float cross_ = min(g_box(q, float2(0.0, -0.05), float2(0.13, 0.46), 0.0), g_box(q, float2(0.0, -0.05), float2(0.46, 0.13), 0.0));
	return min(max(body, -cross_), handle);
}

float g_gem(float2 q)
{
	float crown = g_quad(q, float2(-0.55, 0.62), float2(0.55, 0.62), float2(0.95, 0.18), float2(-0.95, 0.18));
	float pavilion = g_tri(q, float2(-0.95, 0.18), float2(0.95, 0.18), float2(0.0, -0.9));
	float d = min(crown, pavilion);
	float facets = abs(q.y - 0.18) - 0.035;
	facets = min(facets, g_seg(q, float2(-0.25, 0.62), float2(-0.35, 0.18)) - 0.035);
	facets = min(facets, g_seg(q, float2(0.25, 0.62), float2(0.35, 0.18)) - 0.035);
	facets = min(facets, g_seg(q, float2(-0.35, 0.18), float2(0.0, -0.9)) - 0.035);
	facets = min(facets, g_seg(q, float2(0.35, 0.18), float2(0.0, -0.9)) - 0.035);
	return max(d, -max(facets, d + 0.08));
}

float g_gear(float2 q)
{
	float r = length(q);
	float a = g_mod(atan2(q.y, q.x) + 0.3926991, 0.7853982) - 0.3926991;
	float tooth = g_box(float2(r * cos(a), r * sin(a)), float2(0.78, 0.0), float2(0.18, 0.15), 0.05);
	return max(min(g_circle(q, 0.0, 0.66), tooth), -g_circle(q, 0.0, 0.26));
}

float g_sort(float2 q)
{
	float d = g_box(q, float2(-0.32, 0.55), float2(0.55, 0.11), 0.05);
	d = min(d, g_box(q, float2(-0.45, 0.05), float2(0.42, 0.11), 0.05));
	d = min(d, g_box(q, float2(-0.58, -0.45), float2(0.29, 0.11), 0.05));
	d = min(d, g_box(q, float2(0.62, 0.15), float2(0.1, 0.55), 0.03));
	return min(d, g_tri(q, float2(0.3, -0.35), float2(0.94, -0.35), float2(0.62, -0.85)));
}

float g_biohazard(float2 q)
{
	float d = 1e5;
	[unroll] for (int k = 0; k < 3; ++k)
	{
		float a = 1.5707963 + k * 2.0943951;
		float2 dir = float2(cos(a), sin(a));
		d = min(d, max(g_circle(q, 0.36 * dir, 0.5), -g_circle(q, 0.52 * dir, 0.34)));
	}
	d = max(d, -g_circle(q, 0.0, 0.13));
	d = min(d, max(g_circle(q, 0.0, 0.42), -g_circle(q, 0.0, 0.32)));
	return max(d, -g_circle(q, 0.0, 0.12));
}

float g_bolt(float2 q)
{
	float2 v[6] = { float2(0.18, 0.95), float2(-0.55, -0.08), float2(-0.05, -0.08), float2(-0.22, -0.95),
		float2(0.55, 0.12), float2(0.06, 0.12) };
	return g_poly(q, v, 6);
}

float g_flame(float2 q)
{
	float outer = g_smin(g_circle(q, float2(0.0, -0.32), 0.55),
		g_tri(q, float2(-0.48, -0.2), float2(0.05, 0.95), float2(0.5, -0.2)), 0.25);
	float inner = g_smin(g_circle(q, float2(0.02, -0.48), 0.24),
		g_tri(q, float2(-0.2, -0.42), float2(0.06, 0.1), float2(0.24, -0.42)), 0.1);
	return max(outer, -inner);
}

float g_psi(float2 q)
{
	float d = g_cap(q, float2(0.0, -0.9), float2(0.0, 0.88), 0.1);
	d = min(d, max(abs(length(q - float2(0.0, 0.3)) - 0.58) - 0.1, q.y - 0.3));
	d = min(d, g_cap(q, float2(-0.58, 0.3), float2(-0.58, 0.82), 0.1));
	d = min(d, g_cap(q, float2(0.58, 0.3), float2(0.58, 0.82), 0.1));
	return min(d, g_cap(q, float2(-0.32, -0.88), float2(0.32, -0.88), 0.1));
}

float g_claw(float2 q)
{
	float d = 1e5;
	[unroll] for (int k = 0; k < 3; ++k)
	{
		float ox = -0.5 + 0.5 * k;
		float lift = 0.1 * abs(k - 1);
		d = min(d, g_cap(q, float2(ox - 0.28, -0.85 + lift), float2(ox + 0.3, 0.85 - lift), 0.09));
	}
	return d;
}

float g_bullet(float2 q)
{
	float tip = max(g_ellipse(q, float2(0.0, 0.12), float2(0.34, 0.85)), -(q.y - 0.12));
	float d = min(min(tip, g_box(q, float2(0.0, -0.38), float2(0.34, 0.5), 0.04)), g_box(q, float2(0.0, -0.84), float2(0.4, 0.08), 0.03));
	return max(d, -g_box(q, float2(0.0, 0.05), float2(0.4, 0.035), 0.0));
}

// a hammer: the strike
float g_impact(float2 q)
{
	float d = g_box(q, float2(-0.1, 0.5), float2(0.62, 0.26), 0.07);
	d = min(d, g_box(q, float2(0.62, 0.5), float2(0.1, 0.32), 0.04));
	return min(d, g_cap(q, float2(-0.1, 0.3), float2(-0.1, -0.9), 0.12));
}

float g_burst(float2 q)
{
	float t = abs(frac(atan2(q.y, q.x) / 0.7853982) - 0.5) * 2.0;
	return (length(q) - (0.42 + 0.55 * pow(t, 1.6))) * 0.6;
}

float g_heart(float2 q)
{
	float2 p = float2(abs(q.x), q.y + 0.78) / 1.05;
	float d;
	if (p.x + p.y > 1.0)
		d = length(p - float2(0.25, 0.75)) - 0.3535534;
	else
	{
		float m = max(p.x + p.y, 0.0) * 0.5;
		d = sqrt(min(dot(p - float2(0.0, 1.0), p - float2(0.0, 1.0)), dot(p - m, p - m))) * sign(p.x - p.y);
	}
	return d * 1.05;
}

float g_drop(float2 q)
{
	return g_smin(g_circle(q, float2(0.0, -0.32), 0.56), g_tri(q, float2(-0.42, -0.1), float2(0.0, 0.95), float2(0.42, -0.1)), 0.18);
}

float g_runner(float2 q)
{
	float d = g_circle(q, float2(0.32, 0.72), 0.18);
	d = min(d, g_cap(q, float2(0.15, 0.4), float2(-0.08, -0.12), 0.12));
	d = min(d, g_cap(q, float2(0.12, 0.32), float2(0.5, 0.18), 0.08));
	d = min(d, g_cap(q, float2(0.5, 0.18), float2(0.62, 0.42), 0.08));
	d = min(d, g_cap(q, float2(0.12, 0.32), float2(-0.22, 0.4), 0.08));
	d = min(d, g_cap(q, float2(-0.22, 0.4), float2(-0.46, 0.18), 0.08));
	d = min(d, g_cap(q, float2(-0.08, -0.12), float2(0.3, -0.42), 0.1));
	d = min(d, g_cap(q, float2(0.3, -0.42), float2(0.22, -0.88), 0.1));
	d = min(d, g_cap(q, float2(-0.08, -0.12), float2(-0.38, -0.48), 0.1));
	return min(d, g_cap(q, float2(-0.38, -0.48), float2(-0.78, -0.5), 0.1));
}

float g_weight(float2 q)
{
	float bell = min(g_circle(q, float2(0.0, -0.25), 0.62), g_box(q, float2(0.0, -0.75), float2(0.48, 0.14), 0.06));
	float handle = max(g_box(q, float2(0.0, 0.5), float2(0.48, 0.4), 0.3), -g_box(q, float2(0.0, 0.47), float2(0.27, 0.23), 0.14));
	return min(bell, handle);
}

float g_clock(float2 q)
{
	float d = abs(length(q) - 0.78) - 0.11;
	d = min(d, g_cap(q, 0.0, float2(0.0, 0.5), 0.075));
	return min(d, g_cap(q, 0.0, float2(0.38, -0.12), 0.075));
}

float g_wrench(float2 q)
{
	float2 r = g_rot(q, 0.7853982);
	float d = g_cap(r, float2(0.0, -0.85), float2(0.0, 0.3), 0.14);
	d = min(d, max(g_circle(r, float2(0.0, 0.55), 0.36), -g_box(r, float2(0.0, 0.82), float2(0.14, 0.3), 0.0)));
	return min(d, max(g_circle(r, float2(0.0, -0.7), 0.28), -g_circle(r, float2(0.0, -0.7), 0.13)));
}

float g_crosshair(float2 q)
{
	float2 a = abs(q);
	float d = abs(length(q) - 0.62) - 0.09;
	d = min(d, g_box(a, float2(0.0, 0.78), float2(0.07, 0.22), 0.0));
	d = min(d, g_box(a, float2(0.78, 0.0), float2(0.22, 0.07), 0.0));
	return min(d, g_circle(q, 0.0, 0.12));
}

float g_hand(float2 q)
{
	float d = g_box(q, float2(0.02, -0.38), float2(0.5, 0.42), 0.22);
	d = min(d, g_cap(q, float2(-0.36, -0.1), float2(-0.36, 0.5), 0.11));
	d = min(d, g_cap(q, float2(-0.12, -0.1), float2(-0.12, 0.78), 0.11));
	d = min(d, g_cap(q, float2(0.12, -0.1), float2(0.12, 0.82), 0.11));
	d = min(d, g_cap(q, float2(0.36, -0.1), float2(0.36, 0.6), 0.11));
	return min(d, g_cap(q, float2(0.45, -0.45), float2(0.82, -0.05), 0.12));
}

float g_gauge(float2 q)
{
	float d = g_ring_sector(q + float2(0.0, 0.2), 0.63, 0.87, 1.5707963, 1.9477874);
	d = min(d, g_cap(q, float2(0.0, -0.2), float2(0.45, 0.32), 0.08));
	return min(d, g_circle(q, float2(0.0, -0.2), 0.16));
}

float g_shield(float2 q)
{
	float outer = min(g_box(q, float2(0.0, 0.38), float2(0.74, 0.5), 0.12),
		max(g_ellipse(q, float2(0.0, 0.12), float2(0.74, 1.0)), q.y - 0.12));
	// solid, with a thin band cut in from the edge
	return max(outer, -max(outer + 0.13, -(outer + 0.21)));
}

float g_cartridge(float2 q)
{
	float d = 1e5;
	[unroll] for (int k = -1; k <= 1; ++k)
	{
		float ox = 0.5 * k;
		float tip = max(g_ellipse(q, float2(ox, 0.3), float2(0.17, 0.6)), -(q.y - 0.3));
		float round_ = min(min(tip, g_box(q, float2(ox, -0.3), float2(0.17, 0.6), 0.03)), g_box(q, float2(ox, -0.86), float2(0.2, 0.06), 0.02));
		d = min(d, max(round_, -g_box(q, float2(ox, 0.24), float2(0.25, 0.03), 0.0)));
	}
	return d;
}

float g_moon(float2 q) { return max(g_circle(q, 0.0, 0.82), -g_circle(q, float2(0.38, 0.28), 0.66)); }

float g_upgrade(float2 q)
{
	float2 a[6] = { float2(-0.8, -0.05), float2(0.0, 0.75), float2(0.8, -0.05), float2(0.5, -0.05), float2(0.0, 0.43), float2(-0.5, -0.05) };
	float2 b[6] = { float2(-0.8, -0.7), float2(0.0, 0.1), float2(0.8, -0.7), float2(0.5, -0.7), float2(0.0, -0.22), float2(-0.5, -0.7) };
	return min(g_poly(q, a, 6), g_poly(q, b, 6));
}

float g_pin(float2 q)
{
	float d = g_smin(g_circle(q, float2(0.0, 0.3), 0.55), g_tri(q, float2(-0.47, 0.02), float2(0.0, -0.95), float2(0.47, 0.02)), 0.08);
	return max(d, -g_circle(q, float2(0.0, 0.3), 0.22));
}

float g_keyboard(float2 q)
{
	float d = g_box(q, float2(0.0, 0.0), float2(0.95, 0.62), 0.14);
	float keys = g_box(q, float2(0.0, -0.33), float2(0.42, 0.085), 0.03);
	keys = min(keys, g_box(q, float2(-0.72, -0.33), float2(0.1, 0.085), 0.03));
	keys = min(keys, g_box(q, float2(0.72, -0.33), float2(0.1, 0.085), 0.03));
	[unroll] for (int k = 0; k < 6; ++k)
	{
		keys = min(keys, g_box(q, float2(-0.72 + 0.288 * k, 0.33), float2(0.1, 0.1), 0.03));
		keys = min(keys, g_box(q, float2(-0.72 + 0.288 * k, 0.02), float2(0.1, 0.1), 0.03));
	}
	return max(d, -keys);
}

float g_scales(float2 q)
{
	// the post, the beam, the pivot and the foot
	float d = g_cap(q, float2(0.0, -0.72), float2(0.0, 0.6), 0.07);
	d = min(d, g_cap(q, float2(-0.66, 0.5), float2(0.66, 0.5), 0.07));
	d = min(d, g_circle(q, float2(0.0, 0.66), 0.12));
	d = min(d, g_box(q, float2(0.0, -0.8), float2(0.4, 0.08), 0.04));
	// a pan on strings under either end of the beam
	[unroll] for (int k = -1; k <= 1; k += 2)
	{
		float x = 0.6 * k;
		d = min(d, g_cap(q, float2(x, 0.5), float2(x - 0.26, -0.04), 0.035));
		d = min(d, g_cap(q, float2(x, 0.5), float2(x + 0.26, -0.04), 0.035));
		d = min(d, max(g_circle(q, float2(x, -0.04), 0.32), q.y + 0.04));
	}
	return d;
}

// A directional pad: the whole of it (part 1), or one arm (2 up, 3 right, 4 down, 5 left).
float g_dpad(float2 q, float part)
{
	if (part < 1.5)
		return min(g_box(q, 0.0, float2(0.3, 0.92), 0.12), g_box(q, 0.0, float2(0.92, 0.3), 0.12));
	float2 a = part < 2.5 ? q : part < 3.5 ? float2(-q.y, q.x) : part < 4.5 ? -q : float2(q.y, -q.x);
	return max(g_box(a, float2(0.0, 0.46), float2(0.3, 0.46), 0.12), 0.2 - a.y);
}

// Signs on the buttons of a gamepad.
float g_pad_circle(float2 q) { return abs(length(q) - 0.66) - 0.11; }
float g_pad_square(float2 q) { return abs(g_box(q, 0.0, 0.62, 0.1)) - 0.11; }
float g_pad_triangle(float2 q) { return abs(g_tri(q, float2(-0.7, -0.46), float2(0.0, 0.76), float2(0.7, -0.46))) - 0.11; }
float g_pad_cross(float2 q) { return min(g_cap(q, float2(-0.6, -0.6), 0.6, 0.12), g_cap(q, float2(-0.6, 0.6), float2(0.6, -0.6), 0.12)); }
float g_pad_stick(float2 q) { return min(abs(length(q) - 0.84) - 0.08, length(q) - 0.5); }

float g_pad_menu(float2 q)
{
	q = abs(q);
	return min(g_cap(q, 0.0, float2(0.52, 0.0), 0.1), g_cap(q, float2(0.0, 0.42), float2(0.52, 0.42), 0.1));
}

float g_pad_view(float2 q)
{
	float front = g_box(q, float2(0.2, -0.17), float2(0.48, 0.38), 0.16);
	float back = abs(g_box(q, float2(-0.2, 0.17), float2(0.44, 0.34), 0.14)) - 0.08;
	return min(max(back, 0.1 - front), abs(front + 0.06) - 0.08);
}

float g_pad_touch(float2 q) { return min(abs(g_box(q, 0.0, float2(0.86, 0.56), 0.16)) - 0.08, g_circle(q, float2(0.0, 0.0), 0.16)); }

// A round stroke of the circle at c: from the middle angle (0 up, clockwise) half_angle to both sides.
float g_arc(float2 q, float2 c, float r, float middle, float half_angle, float w)
{
	float2 m = float2(sin(middle), cos(middle));
	q -= c;
	q = float2(abs(q.x * m.y - q.y * m.x), dot(q, m));
	float2 e = float2(sin(half_angle), cos(half_angle));
	return (e.y * q.x > e.x * q.y ? length(q - e * r) : abs(length(q) - r)) - w;
}

// The bowl of B, P and R: straight from the spine, a half circle on the right.
float g_bowl(float2 q, float top, float bottom, float right, float w)
{
	float r = (top - bottom) * 0.5;
	float middle = (top + bottom) * 0.5;
	float2 c = float2(right - r, middle);
	float bars = g_cap(float2(q.x, middle + abs(q.y - middle)), float2(-0.38, top), float2(c.x, top), w);
	return min(bars, g_arc(q, c, r, 1.5707963, 1.5707963, w));
}

// The letters, digits and signs written on a gamepad's buttons, as strokes: no font of the game is sharp at every size.
float g_letter(float2 q, int c)
{
	const float w = 0.145;
	float spine = g_cap(q, float2(-0.38, -0.7), float2(-0.38, 0.7), w);
	switch (c)
	{
	case 1: // A
		q.x = abs(q.x);
		return min(g_cap(q, float2(0.0, 0.7), float2(0.54, -0.7), w), g_cap(q, float2(0.0, -0.24), float2(0.34, -0.24), w * 0.9));
	case 2: // B
		return min(spine, min(g_bowl(q, 0.7, 0.03, 0.36, w), g_bowl(q, 0.03, -0.7, 0.44, w)));
	case 3: // X
		q = abs(q);
		return g_cap(q, 0.0, float2(0.5, 0.7), w);
	case 4: // Y
		return min(g_cap(float2(abs(q.x), q.y), float2(0.52, 0.7), float2(0.0, -0.06), w), g_cap(q, float2(0.0, -0.06), float2(0.0, -0.7), w));
	case 5: // L
		return min(spine, g_cap(q, float2(-0.38, -0.7), float2(0.4, -0.7), w));
	case 6: // R
		return min(min(spine, g_bowl(q, 0.7, -0.06, 0.42, w)), g_cap(q, float2(0.02, -0.06), float2(0.44, -0.7), w));
	case 7: // T
		return min(g_cap(q, float2(-0.5, 0.7), float2(0.5, 0.7), w), g_cap(q, float2(0.0, 0.7), float2(0.0, -0.7), w));
	case 8: // Z
		return min(g_cap(q, float2(0.44, 0.7), float2(-0.44, -0.7), w), min(g_cap(q, float2(-0.44, 0.7), float2(0.44, 0.7), w),
			g_cap(q, float2(-0.44, -0.7), float2(0.44, -0.7), w)));
	case 9: // P
		return min(spine, g_bowl(q, 0.7, -0.08, 0.44, w));
	case 10: // S: two circles that touch, the upper open on the right, the lower on the left
		return min(g_arc(q, float2(0.0, 0.35), 0.35, -1.05, 2.0916, w), g_arc(q, float2(0.0, -0.35), 0.35, 2.0916, 2.0916, w));
	case 11: // 1
		return min(g_cap(q, float2(0.08, 0.7), float2(0.08, -0.7), w), g_cap(q, float2(0.08, 0.7), float2(-0.26, 0.42), w));
	case 12: // 2: the diagonal leaves the arc along its tangent
		return min(g_arc(q, float2(0.0, 0.33), 0.38, 0.4974, 1.8064, w),
			min(g_cap(q, float2(0.282, 0.076), float2(-0.417, -0.7), w), g_cap(q, float2(-0.417, -0.7), float2(0.42, -0.7), w)));
	case 13: // 3
		q.y = abs(q.y);
		return min(g_arc(q, float2(0.0, 0.35), 0.35, 1.0036, 2.138, w), g_cap(q, float2(-0.12, 0.0), 0.0, w));
	case 14: // 4
		return min(g_cap(q, float2(0.2, 0.7), float2(0.2, -0.7), w), min(g_cap(q, float2(0.2, 0.7), float2(-0.46, -0.26), w),
			g_cap(q, float2(-0.46, -0.26), float2(0.48, -0.26), w)));
	case 15: // +
		q = abs(q);
		return g_cap(q, 0.0, q.x > q.y ? float2(0.6, 0.0) : float2(0.0, 0.6), w);
	default: // -
		return g_cap(q, float2(-0.6, 0.0), float2(0.6, 0.0), w);
	}
}

// One letter of g_letter, or two side by side: the first and 32 times the second.
float g_pad_letters(float2 q, float code)
{
	int c = int(code + 0.5);
	int second = c / 32;
	if (second == 0)
		return g_letter(q / 0.9, c) * 0.9;
	q /= 0.72;
	return min(g_letter(q + float2(0.66, 0.0), c - second * 32), g_letter(q - float2(0.66, 0.0), second)) * 0.72;
}

// The body of a shoulder button: 1 the left bumper, 2 the right one, 3 the left trigger, 4 the right one. Its outer
// upper corner is the round one.
float g_pad_shoulder(float2 q, float part)
{
	bool trigger = part > 2.5;
	if (fmod(part + 0.5, 2.0) < 1.0)
		q.x = -q.x;
	float2 b = trigger ? float2(0.86, 0.94) : float2(1.0, 0.62);
	float r = q.y < 0.0 ? (trigger ? 0.3 : 0.2) : q.x < 0.0 ? (trigger ? 0.84 : 0.56) : (trigger ? 0.46 : 0.2);
	float2 d = abs(q) - b + r;
	return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
}

// The net: a globe with its meridian and two parallels.
float g_globe(float2 q)
{
	float d = min(abs(length(q) - 0.76) - 0.08, abs(g_ellipse(q, 0.0, float2(0.35, 0.77))) - 0.07);
	return min(d, g_box(float2(q.x, abs(q.y)), float2(0.0, 0.31), float2(0.76, 0.07), 0.0));
}

// Once more: an open ring that ends in an arrow.
float g_again(float2 q)
{
	return min(g_arc(q, float2(0.0, -0.04), 0.64, 3.2289, 2.5307, 0.12), g_tri(q, float2(0.0, 0.96), float2(0.0, 0.2), float2(0.64, 0.58)));
}

// A triangle with an exclamation mark.
float g_warning(float2 q)
{
	float d = g_tri(q, float2(0.0, 0.9), float2(0.96, -0.88), float2(-0.96, -0.88));
	d = max(d, -d - 0.17);
	return min(d, min(g_box(q, float2(0.0, -0.04), float2(0.1, 0.24), 0.0), g_box(q, float2(0.0, -0.48), float2(0.1, 0.1), 0.0)));
}

float g_bin(float2 q)
{
	float d = min(g_box(q, float2(0.0, 0.53), float2(0.68, 0.11), 0.0), g_box(q, float2(0.0, 0.76), float2(0.24, 0.12), 0.0));
	d = min(d, g_box(q, float2(0.0, -0.29), float2(0.1, 0.59), 0.0));
	return min(d, g_quad(float2(abs(q.x), q.y), float2(0.36, 0.3), float2(0.56, 0.3), float2(0.46, -0.88), float2(0.28, -0.88)));
}

// -------------------------------------------------------------------------------------------------
// The signs from here are laid out on a sheet of 100 by 100 with y down; g_sheet leads there, G_SHEET back.
static const float G_SHEET = 1.0 / 46.0;
float2 g_sheet(float2 q) { return float2(50.0 + 46.0 * q.x, 50.0 - 46.0 * q.y); }
// The same with the right half folded over the left: x from the middle.
float2 g_fold(float2 q) { return float2(abs(46.0 * q.x), 50.0 - 46.0 * q.y); }

float g_stand(float2 q)
{
	float2 s = g_fold(q);
	float d = min(g_circle(s, float2(0.0, 12.0), 10.0), g_quad(s, float2(-16.0, 26.0), float2(16.0, 26.0), float2(12.0, 58.0), float2(-12.0, 58.0)));
	d = min(d, g_cap(s, float2(14.0, 30.0), float2(20.0, 56.0), 4.0));
	return min(d, g_cap(s, float2(6.0, 58.0), float2(7.0, 92.0), 5.5)) * G_SHEET;
}

float g_crouch(float2 q)
{
	float2 s = g_sheet(q);
	float d = min(g_circle(s, float2(60.0, 24.0), 10.0), g_cap(s, float2(54.0, 42.0), float2(40.0, 62.0), 9.0));
	d = min(d, g_cap(s, float2(42.0, 66.0), float2(66.0, 64.0), 6.0));
	d = min(d, min(g_cap(s, float2(66.0, 64.0), float2(62.0, 90.0), 5.0), g_cap(s, float2(62.0, 90.0), float2(72.0, 90.0), 5.0)));
	d = min(d, min(g_cap(s, float2(38.0, 68.0), float2(44.0, 90.0), 5.0), g_cap(s, float2(44.0, 90.0), float2(30.0, 90.0), 5.0)));
	return min(d, g_cap(s, float2(58.0, 44.0), float2(78.0, 52.0), 3.5)) * G_SHEET;
}

float g_paw(float2 q)
{
	float2 s = g_fold(q);
	float d = g_ellipse(s, float2(0.0, 68.0), float2(24.0, 19.0));
	d = min(d, g_ellipse(s, float2(32.0, 46.0), float2(10.0, 13.0)));
	return min(d, g_ellipse(s, float2(12.0, 26.0), float2(10.0, 14.0))) * G_SHEET;
}

float g_exit(float2 q)
{
	float2 s = g_sheet(q);
	s.y = 50.0 + abs(s.y - 50.0);
	float d = min(g_cap(s, float2(56.0, 90.0), float2(14.0, 90.0), 4.5), g_cap(s, float2(14.0, 50.0), float2(14.0, 90.0), 4.5));
	return min(d, min(g_cap(s, float2(36.0, 50.0), float2(84.0, 50.0), 5.0), g_cap(s, float2(68.0, 70.0), float2(88.0, 50.0), 5.0))) * G_SHEET;
}

float g_stash(float2 q)
{
	float2 s = g_fold(q);
	return min(g_tri(s, float2(0.0, 10.0), float2(20.0, 46.0), float2(-20.0, 46.0)),
		g_tri(s, float2(24.0, 54.0), float2(44.0, 90.0), float2(4.0, 90.0))) * G_SHEET;
}

float g_swords(float2 q)
{
	float2 s = g_fold(q);
	float d = min(g_cap(s, float2(36.0, 12.0), float2(0.0, 48.0), 4.0), g_cap(s, float2(0.0, 48.0), float2(24.0, 72.0), 4.0));
	return min(d, min(g_cap(s, float2(12.0, 86.0), float2(38.0, 60.0), 4.0), g_cap(s, float2(28.0, 76.0), float2(40.0, 90.0), 4.0))) * G_SHEET;
}

float g_grenade(float2 q)
{
	float2 s = g_sheet(q);
	float d = g_ellipse(s, float2(44.0, 62.0), float2(27.0, 32.0));
	d = max(d, 2.0 - abs(abs(s.x - 44.0) - 10.0));
	d = max(d, 2.0 - min(abs(abs(s.y - 66.0) - 16.0), abs(s.y - 66.0)));
	d = min(d, g_box(s, float2(44.0, 22.0), float2(11.0, 8.0), 2.0));
	d = min(d, min(g_cap(s, float2(52.0, 17.0), float2(74.0, 24.0), 4.0), g_cap(s, float2(74.0, 24.0), float2(80.0, 50.0), 4.0)));
	return min(d, abs(length(s - float2(22.0, 18.0)) - 8.0) - 3.0) * G_SHEET;
}

float g_lamp(float2 q)
{
	float2 s = g_sheet(q);
	float d = min(g_circle(s, float2(50.0, 36.0), 31.0), g_quad(s, float2(28.0, 52.0), float2(72.0, 52.0), float2(63.0, 74.0), float2(37.0, 74.0)));
	d = max(d, -g_arc(float2(s.x, -s.y), float2(50.0, -36.0), 19.5, 5.5414, 0.5672, 2.5));
	return min(d, min(g_cap(s, float2(40.0, 82.0), float2(60.0, 82.0), 3.5), g_cap(s, float2(45.0, 93.0), float2(55.0, 93.0), 3.5))) * G_SHEET;
}

float g_goggles(float2 q)
{
	float2 s = g_fold(q);
	float d = min(g_circle(s, float2(22.0, 56.0), 23.0), g_box(s, float2(0.0, 54.0), float2(8.0, 6.0), 0.0));
	d = min(d, min(g_cap(s, float2(44.0, 48.0), float2(44.0, 24.0), 3.5), g_cap(s, float2(44.0, 24.0), float2(0.0, 24.0), 3.5)));
	return max(d, -g_circle(s, float2(22.0, 56.0), 11.0)) * G_SHEET;
}

float g_pack(float2 q)
{
	float2 s = g_fold(q);
	float d = max(g_box(s, float2(0.0, 60.0), float2(30.0, 34.0), 12.0), 2.5 - abs(s.y - 48.0));
	d = max(d, -g_box(s, float2(0.0, 70.0), float2(18.0, 12.0), 3.0));
	d = min(d, g_box(s, float2(0.0, 70.0), float2(12.0, 6.0), 1.0));
	return min(d, max(abs(length(s - float2(0.0, 24.0)) - 13.0) - 4.0, s.y - 27.0)) * G_SHEET;
}

float g_sound(float2 q)
{
	float2 s = g_sheet(q);
	float2 c = float2(20.0, 50.0);
	float d = min(g_circle(s, c, 9.0), g_arc(s, c, 26.0, 1.5707963, 0.6632, 4.0));
	return min(d, min(g_arc(s, c, 45.0, 1.5707963, 0.6632, 4.0), g_arc(s, c, 64.0, 1.5707963, 0.6632, 4.0))) * G_SHEET;
}

float g_radio(float2 q)
{
	float2 s = g_sheet(q);
	float d = min(g_box(s, float2(50.0, 61.0), float2(28.0, 35.0), 6.0), g_cap(s, float2(32.0, 4.0), float2(32.0, 30.0), 4.0));
	d = max(d, -g_box(s, float2(50.0, 45.0), float2(18.0, 9.0), 2.0));
	return max(d, -g_box(s, float2(50.0, 72.5 + (s.y > 72.5 ? 6.0 : -6.0)), float2(18.0, 2.5), 0.0)) * G_SHEET;
}

float g_rifle(float2 q)
{
	float2 s = g_sheet(q);
	float d = min(g_quad(s, float2(2.0, 42.0), float2(28.0, 38.0), float2(28.0, 50.0), float2(5.0, 62.0)), g_box(s, float2(44.0, 44.0), float2(18.0, 7.0), 1.5));
	d = min(d, min(g_box(s, float2(71.0, 44.0), float2(8.0, 5.0), 1.5), g_cap(s, float2(76.0, 42.0), float2(97.0, 42.0), 2.2)));
	d = min(d, g_quad(s, float2(44.0, 50.0), float2(55.0, 50.0), float2(63.0, 72.0), float2(52.0, 75.0)));
	d = min(d, g_quad(s, float2(28.0, 48.0), float2(37.0, 48.0), float2(33.0, 67.0), float2(24.0, 67.0)));
	return min(d, min(g_cap(s, float2(89.0, 42.0), float2(89.0, 34.0), 1.8), g_cap(s, float2(50.0, 38.0), float2(54.0, 33.0), 1.8))) * G_SHEET;
}

float g_knife(float2 q)
{
	// along the blade and across it
	float2 s = g_rot(q, 0.7853982) * 46.0;
	float d = min(g_box(s, float2(-37.0, 0.0), float2(19.0, 6.0), 4.0), g_box(s, float2(-15.5, 0.0), float2(2.5, 11.0), 2.0));
	return min(d, g_quad(s, float2(-11.0, 6.0), float2(56.0, 6.0), float2(40.0, -6.0), float2(-11.0, -6.0))) * G_SHEET;
}

float g_binocular(float2 q)
{
	float2 s = g_fold(q);
	float d = g_quad(s, float2(12.0, 32.0), float2(30.0, 32.0), float2(42.0, 84.0), float2(9.0, 84.0));
	d = min(d, g_box(s, float2(21.0, 21.0), float2(10.0, 7.0), 3.0));
	return min(d, g_box(s, float2(0.0, 50.0), float2(14.0, 8.0), 0.0)) * G_SHEET;
}

float g_lock(float2 q)
{
	float2 p = float2(abs(q.x), q.y - 0.32);
	float bow = max(abs(p.y > 0.0 ? length(p) - 0.39 : p.x - 0.39) - 0.09, -q.y - 0.4);
	float hole = min(g_circle(q, float2(0.0, -0.32), 0.16), g_box(q, float2(0.0, -0.5), float2(0.08, 0.18), 0.0));
	return max(min(bow, g_box(q, float2(0.0, -0.4), float2(0.72, 0.48), 0.12)), -hole);
}

float g_door(float2 q)
{
	float frame = max(g_box(q, float2(0.0, 0.0), float2(0.68, 0.92), 0.04), -g_box(q, float2(0.0, -0.14), float2(0.48, 0.86), 0.0));
	float leaf = g_quad(q, float2(-0.48, 0.72), float2(0.2, 0.52), float2(0.2, -1.0), float2(-0.48, -0.92));
	return min(frame, max(leaf, -g_circle(q, float2(0.02, -0.16), 0.1)));
}

float g_steer(float2 q)
{
	float d = min(abs(length(q) - 0.82) - 0.1, g_circle(q, float2(0.0, 0.0), 0.26));
	return min(d, min(g_cap(q, float2(-0.82, 0.0), float2(0.82, 0.0), 0.1), g_cap(q, float2(0.0, 0.0), float2(0.0, -0.82), 0.1)));
}

float g_bed(float2 q)
{
	float d = min(g_cap(q, float2(-0.88, 0.56), float2(-0.88, -0.68), 0.09), g_cap(q, float2(-0.88, -0.32), float2(0.88, -0.32), 0.11));
	d = min(d, g_cap(q, float2(0.88, -0.12), float2(0.88, -0.68), 0.09));
	return min(d, min(g_circle(q, float2(-0.52, 0.04), 0.22), g_box(q, float2(0.34, 0.02), float2(0.54, 0.22), 0.12)));
}

float g_talk(float2 q)
{
	float d = min(g_box(q, float2(0.0, 0.16), float2(0.88, 0.56), 0.28), g_tri(q, float2(-0.48, -0.32), float2(-0.48, -0.88), float2(0.08, -0.32)));
	return max(d, -g_circle(float2(min(abs(q.x), abs(abs(q.x) - 0.4)), q.y), float2(0.0, 0.16), 0.12));
}

// someone who lies, and the way he is dragged
float g_drag(float2 q)
{
	float d = min(g_circle(q, float2(0.68, -0.56), 0.24), g_cap(q, float2(-0.48, -0.68), float2(0.28, -0.68), 0.2));
	d = min(d, g_cap(q, float2(-0.52, -0.6), float2(-0.8, -0.2), 0.08));
	d = min(d, g_cap(q, float2(-0.32, 0.32), float2(0.84, 0.32), 0.11));
	return min(d, g_tri(q, float2(-0.2, 0.84), float2(-0.2, -0.2), float2(-0.88, 0.32)));
}

float g_disk(float2 q)
{
	float d = max(g_box(q, float2(0.0, 0.0), float2(0.84, 0.84), 0.1), -g_box(q, float2(0.0, 0.55), float2(0.42, 0.28), 0.0));
	d = min(d, g_box(q, float2(0.2, 0.55), float2(0.08, 0.18), 0.0));
	return max(d, -g_box(q, float2(0.0, -0.42), float2(0.54, 0.34), 0.0));
}

float g_flask(float2 q)
{
	float d = min(g_box(q, float2(0.0, 0.8), float2(0.24, 0.12), 0.04), g_box(q, float2(0.0, 0.54), float2(0.16, 0.14), 0.0));
	d = min(d, g_box(q, float2(0.0, -0.22), float2(0.48, 0.70), 0.24));
	return max(d, -g_box(q, float2(0.0, 0.0), float2(0.32, 0.08), 0.0));
}

float g_void(float2 q)
{
	return min(abs(length(q) - 0.82) - 0.1, g_cap(q, float2(-0.58, 0.58), float2(0.58, -0.58), 0.1));
}

// The signs of the medicines that work, after those of the original.
float g_head(float2 q)
{
	float brain = g_ellipse(q, float2(0.04, 0.27), float2(0.46, 0.31));
	float2 face[6] = { float2(-0.42, 0.3), float2(-0.54, -0.02), float2(-0.4, -0.14), float2(-0.38, -0.36), float2(-0.1, -0.4), float2(0.5, 0.2) };
	float2 nape[6] = { float2(-0.12, -0.1), float2(-0.1, -0.52), float2(0.42, -0.52), float2(0.36, -0.2), float2(0.5, 0.24), float2(0.0, 0.1) };
	float folds = min(g_cap(q, float2(-0.26, 0.3), float2(-0.02, 0.42), 0.028), g_cap(q, float2(-0.02, 0.42), float2(0.2, 0.34), 0.028));
	folds = min(folds, min(g_cap(q, float2(-0.14, 0.14), float2(0.1, 0.22), 0.028), g_cap(q, float2(0.1, 0.22), float2(0.34, 0.14), 0.028)));
	folds = min(folds, g_cap(q, float2(0.2, 0.34), float2(0.3, 0.42), 0.028));
	return min(abs(brain) - 0.045, min(max(min(g_poly(q, face, 6), g_poly(q, nape, 6)), -brain), max(folds, brain)));
}

float g_arm(float2 q)
{
	float fore = g_smin(g_box(q, float2(-0.24, 0.58), float2(0.19, 0.13), 0.08), g_cap(q, float2(-0.3, 0.42), float2(-0.38, -0.22), 0.13), 0.08);
	float upper = g_smin(g_cap(q, float2(-0.3, -0.4), float2(0.26, -0.32), 0.17), g_circle(q, float2(0.0, -0.2), 0.23), 0.08);
	upper = g_smin(upper, g_cap(q, float2(0.3, -0.2), float2(0.4, 0.08), 0.2), 0.1);
	return g_smin(fore, upper, 0.05);
}

float g_plus(float2 q, float arm, float thick) { return min(g_box(q, 0.0, float2(arm, thick), 0.02), g_box(q, 0.0, float2(thick, arm), 0.02)); }

float g_healed_drop(float2 q)
{
	float drop = g_smin(g_circle(q, float2(0.0, -0.22), 0.42), g_tri(q, float2(-0.33, -0.06), float2(0.0, 0.68), float2(0.33, -0.06)), 0.12);
	return max(drop, -g_plus(q - float2(0.0, -0.24), 0.25, 0.085));
}

// What takes the dose out: a trefoil whose lower blade is an arrow down.
float g_dose_out(float2 q)
{
	float d = g_circle(q, 0.0, 0.17);
	d = min(d, g_ring_sector(float2(abs(q.x), q.y), 0.3, 0.92, 0.5235988, 0.5235988));
	d = min(d, g_box(q, float2(0.0, -0.42), float2(0.13, 0.16), 0.0));
	return min(d, g_tri(q, float2(-0.42, -0.5), float2(0.42, -0.5), float2(0.0, -0.98)));
}

// What is struck dies at once: a knife through a skull, from above.
float g_kill(float2 q)
{
	float2 p = float2(abs(q.x), q.y);
	// along the knife, from its tip to the handle, and across it
	float2 s = float2(q.x + q.y, q.y - q.x) * 0.70710678;
	float skull = min(g_circle(q, float2(0.0, 0.14), 0.56), g_box(q, float2(0.0, -0.42), float2(0.33, 0.24), 0.09));
	float knife = min(g_box(s, float2(1.0, 0.0), float2(0.3, 0.105), 0.06), g_box(s, float2(0.72, 0.0), float2(0.045, 0.2), 0.03));
	knife = min(knife, g_quad(s, float2(0.72, 0.11), float2(-0.9, 0.11), float2(-1.22, -0.11), float2(0.72, -0.11)));
	knife = max(knife, 0.1 - skull);
	skull = max(skull, -min(g_circle(p, float2(0.24, 0.06), 0.165), g_box(p, float2(0.11, -0.6), float2(0.035, 0.11), 0.0)));
	return min(knife, max(skull, -g_tri(q, float2(-0.1, -0.3), float2(0.0, -0.1), float2(0.1, -0.3))));
}

// kind: SUIShapeStyle::Kind, Trefoil (7) and after; part: what a kind of several signs shows
float sd_glyph(float kind, float2 q, float part)
{
	int k = int(kind + 0.5);
	switch (k)
	{
	case 7: return g_trefoil(q);
	case 8: return g_grid(q);
	case 9: return g_pistol(q);
	case 10: return g_helmet(q);
	case 11: return g_cutlery(q);
	case 12: return g_medkit(q);
	case 13: return g_gem(q);
	case 14: return g_gear(q);
	case 15: return g_sort(q);
	case 16: return g_biohazard(q);
	case 17: return g_bolt(q);
	case 18: return g_flame(q);
	case 19: return g_psi(q);
	case 20: return g_claw(q);
	case 21: return g_bullet(q);
	case 22: return g_impact(q);
	case 23: return g_burst(q);
	case 24: return g_heart(q);
	case 25: return g_drop(q);
	case 26: return g_runner(q);
	case 27: return g_weight(q);
	case 28: return g_clock(q);
	case 29: return g_wrench(q);
	case 30: return g_crosshair(q);
	case 31: return g_hand(q);
	case 32: return g_gauge(q);
	case 33: return g_shield(q);
	case 34: return g_cartridge(q);
	case 35: return g_moon(q);
	case 36: return g_upgrade(q);
	case 37: return g_pin(q);
	case 38: return g_keyboard(q);
	case 39: return g_scales(q);
	case 40: return g_dpad(q, part);
	case 41: return g_pad_circle(q);
	case 42: return g_pad_square(q);
	case 43: return g_pad_triangle(q);
	case 44: return g_pad_cross(q);
	case 45: return g_pad_stick(q);
	case 46: return g_pad_menu(q);
	case 47: return g_pad_view(q);
	case 48: return g_pad_touch(q);
	case 49: return g_pad_letters(q, part);
	case 50: return g_pad_shoulder(q, part);
	case 51: return g_globe(q);
	case 52: return g_again(q);
	case 53: return g_warning(q);
	case 54: return g_bin(q);
	case 55: return g_stand(q);
	case 56: return g_crouch(q);
	case 57: return g_paw(q);
	case 58: return g_exit(q);
	case 59: return g_stash(q);
	case 60: return g_swords(q);
	case 61: return g_grenade(q);
	case 62: return g_lamp(q);
	case 63: return g_goggles(q);
	case 64: return g_pack(q);
	case 65: return g_sound(q);
	case 66: return g_radio(q);
	case 67: return g_rifle(q);
	case 68: return g_knife(q);
	case 69: return g_binocular(q);
	case 70: return g_lock(q);
	case 71: return g_door(q);
	case 72: return g_steer(q);
	case 73: return g_bed(q);
	case 74: return g_talk(q);
	case 75: return g_drag(q);
	case 76: return g_disk(q);
	case 77: return g_flask(q);
	case 79: return g_head(q * 0.6 + float2(0.0, 0.04)) / 0.6;
	case 80: return g_arm(q * 0.7 + float2(0.03, 0.05)) / 0.7;
	case 81: return g_plus(q, 0.8, 0.29);
	case 82: return g_healed_drop(q * 0.7) / 0.7;
	case 83: return g_dose_out(q);
	case 84: return g_kill(q);
	default: return g_void(q);
	}
}

#endif

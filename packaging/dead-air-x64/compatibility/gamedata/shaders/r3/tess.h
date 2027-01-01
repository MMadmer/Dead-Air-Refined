#pragma hlsl 2021
#ifndef TESS_H_INCLUDED
#	define TESS_H_INCLUDED

// Output patch constant data.
struct PNPatch
{
    // Geometry cubic control points (excluding corners)
	float3 f3B210	: POSITION3;
	float3 f3B120	: POSITION4;
	float3 f3B021	: POSITION5;
	float3 f3B012	: POSITION6;
	float3 f3B102	: POSITION7;
	float3 f3B201	: POSITION8;
	float3 f3B111	: CENTER;
		
	// Normal quadratic control points (excluding corners)
	float3 f3N110	: NORMAL3;  	
	float3 f3N011	: NORMAL4;
	float3 f3N101	: NORMAL5;
};

struct HS_CONSTANT_DATA_OUTPUT
{
    float	Edges[3]	: SV_TessFactor;
    float	Inside		: SV_InsideTessFactor;
	//float3	www			: DUBBIES;
#ifdef TESS_PN	
	PNPatch	patch;
#endif
};

float triLOD; // the most an edge may be split into, by the size of the model on the screen

// An edge shorter than this on the screen stays whole: what lies between its ends is not seen.
static const float tess_edge_pixels = 8;

// By its length on the screen as if it lay across the view, so both triangles that share it split it alike.
float TessEdge(float3 a, float3 b)
{
	const float depth = max(0.5f * (a.z + b.z), 0.1f);
	const float pixels = distance(a, b) / depth * m_P._m11 * 0.5f * da_frame.screen_res.y;
	return clamp(pixels / tess_edge_pixels, 1, triLOD);
}

// P: the corners in the view's space. A factor belongs to the edge across from its corner.
void ComputeTessFactor(float3 P[3], out float Edges[3] : SV_TessFactor, out float Inside : SV_InsideTessFactor)
{
	Edges[0] = TessEdge(P[1], P[2]);
	Edges[1] = TessEdge(P[2], P[0]);
	Edges[2] = TessEdge(P[0], P[1]);
	Inside = max(Edges[0], max(Edges[1], Edges[2]));
}

// Whether a surface at a place of the view's space faces away from the eye: against the way the eye looks at it, which at
// the sides of the screen is far from the view's axis (a light's view without perspective looks along its axis everywhere).
bool TurnedAway(float3 at, float3 normal)
{
	const float3 way = m_P._m32 * at + float3(0, 0, 1 - m_P._m32);
	return dot(normal, way) > 0.1f * length(way);
}

// How much of a curve a triangle takes. The corner of a thing with flat sides has the mean of its sides for a normal, and a
// curve drawn by it would blow the sides up: past this much between the corners and the triangle it stays flat.
static const float tess_bend_whole = 0.906f;	// the cosine of 25 degrees
static const float tess_bend_none = 0.819f;		// ... and of 35

float TessBend(float3 P[3], float3 N[3])
{
	const float3 side = cross(P[1] - P[0], P[2] - P[0]);
	const float3 turned = abs(float3(dot(side, N[0]), dot(side, N[1]), dot(side, N[2]))) / max(length(side), 1e-9f);
	return smoothstep(tess_bend_none, tess_bend_whole, min(turned.x, min(turned.y, turned.z)));
}

// A third of the way from one corner to the other, moved into the plane the first one's normal stands on.
float3 TessThird(float3 from, float3 to, float3 normal, float bend)
{
	return (2.0f * from + to - bend * dot(to - from, normal) * normal) / 3.0f;
}

void ComputePNPatch(float3 P[3], float3 N[3], out PNPatch patch)
{
	// The cubic's control points on the edges
	const float bend = TessBend(P, N);
	patch.f3B210 = TessThird(P[0], P[1], N[0], bend);
	patch.f3B120 = TessThird(P[1], P[0], N[1], bend);
	patch.f3B021 = TessThird(P[1], P[2], N[1], bend);
	patch.f3B012 = TessThird(P[2], P[1], N[2], bend);
	patch.f3B102 = TessThird(P[2], P[0], N[2], bend);
	patch.f3B201 = TessThird(P[0], P[2], N[0], bend);

	// Center control point
    float3 f3E = ( patch.f3B210 + patch.f3B120 + patch.f3B021 + patch.f3B012 + patch.f3B102 + patch.f3B201 ) / 6.0f;
    float3 f3V = ( P[0].xyz + P[1].xyz + P[2].xyz ) / 3.0f;
    patch.f3B111 = f3E + ( ( f3E - f3V ) / 2.0f );
    
    // Compute the quadratic normal control points, and rotate into world space
    float fV12 = 2.0f * dot( P[1].xyz - P[0].xyz, N[0] + N[1] ) / dot( P[1].xyz - P[0].xyz, P[1].xyz - P[0].xyz );
    patch.f3N110 = normalize( N[0] + N[1] - fV12 * ( P[1].xyz - P[0].xyz ));
    float fV23 = 2.0f * dot( P[2].xyz - P[1].xyz, N[1] + N[2] ) / dot( P[2].xyz - P[1].xyz, P[2].xyz - P[1].xyz );
    patch.f3N011 = normalize( N[1] + N[2] - fV23 * ( P[2].xyz - P[1].xyz ));
    float fV31 = 2.0f * dot( P[0].xyz - P[2].xyz, N[2] + N[0] ) / dot( P[0].xyz - P[2].xyz, P[0].xyz - P[2].xyz );
    patch.f3N101 = normalize( N[2] + N[0] - fV31 * ( P[0].xyz - P[2].xyz ));	
}

void ComputePatchVertex(float3 P[3], float3 N[3], float3 uvw, in PNPatch patch, out float3 Pos, out float3 Norm)
{
	float u = uvw.y;
	float v = uvw.x;
	float w = uvw.z;

	Pos =	P[0] * w * w * w +
			P[1] * u * u * u +
			P[2] * v * v * v +
			patch.f3B210 * 3.0f * w * w * u +
			patch.f3B120 * 3.0f * w * u * u +
			patch.f3B201 * 3.0f * w * w * v +
			patch.f3B021 * 3.0f * u * u * v +
			patch.f3B102 * 3.0f * w * v * v +
			patch.f3B012 * 3.0f * u * v * v +
			patch.f3B111 * 6.0f * w * u * v;
		

	// Compute normal from quadratic control points and barycentric coords
	Norm =	N[0] * w * w +
			N[1] * u * u +
			N[2] * v * v +
			patch.f3N110 * w * u +
			patch.f3N011 * u * v +
			patch.f3N101 * w * v;
}

sampler 	smp_bump_ds;		//	Use D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC, 	D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC
Texture2D 	s_tbumpX;                //	height in the alpha
Texture2D 	s_tdetailBumpX;          //	Error for bump detail

// The relief of a height map: metres from its deepest to its highest.
static const float tess_relief = 0.07f;
// The steepest a relief may rise from an edge. The edges of a triangle stay where they are, for what lies beyond one may
// have another picture, and relief that stood up at once would be a wall with the picture stretched over it.
static const float tess_rise = 0.35f;

// uvw: the weights of the corners 2, 1 and 0, as everywhere in tess.ds. Metres to the nearest edge.
float TessToEdge(float3 P[3], float3 uvw)
{
	const float area = length(cross(P[1] - P[0], P[2] - P[0]));
	const float3 height = area / max(float3(distance(P[0], P[1]), distance(P[2], P[0]), distance(P[1], P[2])), 1e-6f);
	return min(uvw.x * height.x, min(uvw.y * height.y, uvw.z * height.z));
}

// How far the relief stands out of the surface. About the mean of its height map, not from its deepest: what is made with
// flat boards keeps its thickness. span: the texels between two neighbours of the split triangle, for it holds no finer
// relief than that.
float TessRelief(float2 tc, float2 tcd, float2 span, float to_edge)
{
#ifdef USE_TDETAIL
	float2 size;
	s_tbumpX.GetDimensions(size.x, size.y);
	const float level = log2(max(max(span.x * size.x, span.y * size.y), 1.0f));
	float	height = s_tbumpX.SampleLevel(smp_bump_ds, tc, level).w - s_tbumpX.SampleLevel(smp_bump_ds, tc, 16).w;

#	ifdef  USE_TDETAIL_BUMP
	height += (s_tdetailBumpX.SampleLevel(smp_bump_ds, tcd, level).w - 0.5f) * 0.2f;
#	endif

	const float most = tess_rise * to_edge;
	return clamp(height * tess_relief, -most, most);
#else
	return 0;
#endif
}

#endif

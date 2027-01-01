// HOM.cpp: implementation of the CHOM class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "HOM.h"
#include "xrEngine/GameFont.h"
#include "xrCore/_fbox2.h"
#include "xrCore/Tuning.h"

#include <xmmintrin.h>

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CHOM::CHOM()
{
}

CHOM::~CHOM()
{
}

#pragma pack(push, 4)
struct HOM_poly
{
    Fvector v1, v2, v3;
    u32 flags;
};
#pragma pack(pop)

IC float Area(const Fvector& v0, const Fvector& v1, const Fvector& v2)
{
    const float e1 = v0.distance_to(v1);
    const float e2 = v0.distance_to(v2);
    const float e3 = v1.distance_to(v2);

    const float p = (e1 + e2 + e3) / 2.f;
    return _sqrt(p * (p - e1) * (p - e2) * (p - e3));
}

// The triangles of the file with the corners they share. A broken file hides nothing, and the log says so.
static OcclusionMesh LoadOccluders(IReader& file, pcstr name)
{
    IReader* const chunk = file.open_chunk(1);
    if (!chunk)
    {
        Msg("! Occlusion map '%s' has no chunk 1 with its triangles: nothing is hidden by it", name);
        return {};
    }

    const size_t length = chunk->length();
    CDB::Collector CL;
    if (length % sizeof(HOM_poly))
        Msg("! Occlusion map '%s' is damaged: its %zu bytes are no whole number of triangles of %zu, nothing is hidden by it",
            name, length, sizeof(HOM_poly));
    else
    {
        const auto begin = static_cast<const HOM_poly*>(chunk->pointer());
        for (const HOM_poly* poly = begin; poly != begin + length / sizeof(HOM_poly); ++poly)
            CL.add_face_packed_D(poly->v1, poly->v2, poly->v3, poly->flags, 0.01f);
    }
    chunk->close();
    if (!CL.getTS())
        return {};

    xr_vector<OcclusionMesh::Triangle> triangles;
    triangles.reserve(CL.getTS());
    for (const CDB::TRI& triangle : std::span(CL.getT(), CL.getTS()))
    {
        const Fvector& v0 = CL.getV()[triangle.verts[0]];
        const Fvector& v1 = CL.getV()[triangle.verts[1]];
        const Fvector& v2 = CL.getV()[triangle.verts[2]];
        if (Area(v0, v1, v2) < EPS_L)
            Msg("! Invalid HOM triangle (%f,%f,%f)-(%f,%f,%f)-(%f,%f,%f)", VPUSH(v0), VPUSH(v1), VPUSH(v2));
        triangles.push_back({{triangle.verts[0], triangle.verts[1], triangle.verts[2]}, triangle.dummy != 0});
    }
    return {xr_vector<Fvector>(CL.getV(), CL.getV() + CL.getVS()), std::move(triangles)};
}

void CHOM::Load()
{
    if (strstr(Core.Params, "-no_hom") )
        return;

    // Find and open file
    string_path fName;
    FS.update_path(fName, "$level$", "level.hom");
    if (!FS.exist(fName))
    {
        Msg(" WARNING: Occlusion map '%s' not found.", fName);
        return;
    }
    Msg("* Loading HOM: %s", fName);

    IReader* fs = FS.r_open(fName);
    if (!fs)
    {
        Msg("! Occlusion map '%s' cannot be opened: nothing is hidden by it", fName);
        return;
    }
    m_occluders = LoadOccluders(*fs, fName);
    FS.r_close(fs);
    m_enabled = !m_occluders.empty();
}

void CHOM::Unload()
{
    m_enabled = false;
    m_occluders = {};
    m_buffer.draw(m_occluders, m_xform_01, {});
}

void CHOM::Render()
{
    if (!m_enabled)
        return;

    m_time.Begin();
    m_xform_01 = screen_of(Device.mFullTransform);
    m_buffer.draw(m_occluders, m_xform_01, Device.vCameraPosition);
    m_time.End();
}

TaskHandle CHOM::DispatchMTRender()
{
    return TaskScheduler->AddTask("occlusion", [this] { Render(); });
}

// The least and the greatest of eight.
ICF float least_of(__m128 a, __m128 b)
{
    a = _mm_min_ps(a, b);
    a = _mm_min_ps(a, _mm_movehl_ps(a, a));
    return _mm_cvtss_f32(_mm_min_ss(a, _mm_shuffle_ps(a, a, _MM_SHUFFLE(1, 1, 1, 1))));
}

ICF float greatest_of(__m128 a, __m128 b)
{
    a = _mm_max_ps(a, b);
    a = _mm_max_ps(a, _mm_movehl_ps(a, a));
    return _mm_cvtss_f32(_mm_max_ss(a, _mm_shuffle_ps(a, a, _MM_SHUFFLE(1, 1, 1, 1))));
}

BOOL CHOM::visible_box(const Fbox& B) const
{
    const Fmatrix& m = m_xform_01;
    const __m128 x = _mm_set_ps(B.vMax.x, B.vMax.x, B.vMin.x, B.vMin.x);
    const __m128 z = _mm_set_ps(B.vMin.z, B.vMax.z, B.vMax.z, B.vMin.z);
    const __m128 yMin = _mm_set1_ps(B.vMin.y);
    const __m128 yMax = _mm_set1_ps(B.vMax.y);
    const auto transformComponent = [x, z](const __m128 y, const float cx, const float cy, const float cz, const float cw)
    {
        return _mm_add_ps(_mm_add_ps(_mm_add_ps(
            _mm_mul_ps(x, _mm_set1_ps(cx)),
            _mm_mul_ps(y, _mm_set1_ps(cy))),
            _mm_mul_ps(z, _mm_set1_ps(cz))),
            _mm_set1_ps(cw));
    };

    const __m128 clipZMin = transformComponent(yMin, m.i.z, m.j.z, m.k.z, m.c.z);
    const __m128 clipZMax = transformComponent(yMax, m.i.z, m.j.z, m.k.z, m.c.z);
    if (least_of(clipZMin, clipZMax) < EPS)
        return TRUE;

    const __m128 one = _mm_set1_ps(1.f);
    const __m128 inverseWMin = _mm_div_ps(one, transformComponent(yMin, m._14_, m._24_, m._34_, m._44_));
    const __m128 inverseWMax = _mm_div_ps(one, transformComponent(yMax, m._14_, m._24_, m._34_, m._44_));
    const __m128 xMin = _mm_mul_ps(transformComponent(yMin, m.i.x, m.j.x, m.k.x, m.c.x), inverseWMin);
    const __m128 xMax = _mm_mul_ps(transformComponent(yMax, m.i.x, m.j.x, m.k.x, m.c.x), inverseWMax);
    const __m128 yLow = _mm_mul_ps(transformComponent(yMin, m.i.y, m.j.y, m.k.y, m.c.y), inverseWMin);
    const __m128 yHigh = _mm_mul_ps(transformComponent(yMax, m.i.y, m.j.y, m.k.y, m.c.y), inverseWMax);
    return !m_buffer.hidden(least_of(xMin, xMax), least_of(yLow, yHigh), greatest_of(xMin, xMax), greatest_of(yLow, yHigh),
        least_of(_mm_mul_ps(clipZMin, inverseWMin), _mm_mul_ps(clipZMax, inverseWMax)));
}

BOOL CHOM::visible(const Fbox3& B) const
{
    if (!m_enabled)
        return TRUE;
    if (B.contains(Device.vCameraPosition))
        return TRUE;
    return visible_box(B);
}

struct LevelOcclusion
{
    Ivector2 seen;

    void Read(const Tuning::Section& in) { in(seen, "seen", 1, 100000); }
};
static const Tuning::Table<LevelOcclusion> g_occlusion{"engine_occlusion"};

// What was seen is seen for some frames more; what was hidden is asked about again in the next one.
BOOL CHOM::visible(const Fbox& box, u32& next_test) const
{
    if (Device.dwFrame < next_test || !m_enabled || !box.is_valid() || !_valid(box))
        return TRUE;

    const BOOL result = visible_box(box);
    next_test = Device.dwFrame + (result ? ::Random.randI(g_occlusion->seen.x, g_occlusion->seen.y) : 1);
    return result;
}

BOOL CHOM::visible_opening(const sPoly& P) const
{
    if (!m_enabled)
        return TRUE;

    Fbox2 area;
    area.invalidate();
    float depth = flt_max;
    const Fmatrix& m = m_xform_01;
    for (const Fvector& p : P)
    {
        const float z = p.x * m.i.z + p.y * m.j.z + p.z * m.k.z + m.c.z;
        if (z < EPS)
            return TRUE;
        const float iw = 1.f / (p.x * m._14_ + p.y * m._24_ + p.z * m._34_ + m._44_);
        area.modify(Fvector2{(p.x * m.i.x + p.y * m.j.x + p.z * m.k.x + m.c.x) * iw,
            (p.x * m.i.y + p.y * m.j.y + p.z * m.k.y + m.c.y) * iw});
        depth = std::min(depth, z * iw);
    }
    constexpr float round = 1.f / 128.f;
    return !m_buffer.hidden(area.min.x - round, area.min.y - round, area.max.x + round, area.max.y + round, depth);
}

void CHOM::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    m_time.FrameEnd();
    font.OutNext("HOM:          %2.2fms, %u", m_time.result, m_time.count);
    font.OutNext("- visible:    %u", m_enabled ? m_buffer.triangles_drawn() : 0);
    font.OutNext("- total:      %zu", m_occluders.triangles().size());
    m_time.FrameStart();
}
} // namespace xray::render

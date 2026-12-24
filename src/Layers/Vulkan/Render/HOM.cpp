// HOM.cpp: implementation of the CHOM class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "HOM.h"
#include "xrEngine/GameFont.h"

#ifdef DEBUG
#include "xrRender_console.h"
#endif

#include <xmmintrin.h>

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CHOM::CHOM()
{
#ifdef DEBUG
    Device.overlays.Add(this, CRenderDevice::OverlayStatistics);
#endif
}

CHOM::~CHOM()
{
#ifdef DEBUG
    Device.overlays.Remove(this);
#endif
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

    const __m128 clipZMin = transformComponent(yMin, m._13, m._23, m._33, m._43);
    const __m128 clipZMax = transformComponent(yMax, m._13, m._23, m._33, m._43);
    if (least_of(clipZMin, clipZMax) < EPS)
        return TRUE;

    const __m128 one = _mm_set1_ps(1.f);
    const __m128 inverseWMin = _mm_div_ps(one, transformComponent(yMin, m._14, m._24, m._34, m._44));
    const __m128 inverseWMax = _mm_div_ps(one, transformComponent(yMax, m._14, m._24, m._34, m._44));
    const __m128 xMin = _mm_mul_ps(transformComponent(yMin, m._11, m._21, m._31, m._41), inverseWMin);
    const __m128 xMax = _mm_mul_ps(transformComponent(yMax, m._11, m._21, m._31, m._41), inverseWMax);
    const __m128 yLow = _mm_mul_ps(transformComponent(yMin, m._12, m._22, m._32, m._42), inverseWMin);
    const __m128 yHigh = _mm_mul_ps(transformComponent(yMax, m._12, m._22, m._32, m._42), inverseWMax);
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

BOOL CHOM::visible_opening(const Fbox2& B, float depth) const
{
    if (!m_enabled)
        return TRUE;
    constexpr float round = 1.f / 128.f;
    return !m_buffer.hidden(B.min.x - round, B.min.y - round, B.max.x + round, B.max.y + round, depth);
}

// What was seen is seen for some frames more; what was hidden is asked about again in the next one.
BOOL CHOM::visible(const Fbox& box, u32& next_test) const
{
    if (Device.dwFrame < next_test || !m_enabled || !box.is_valid() || !_valid(box))
        return TRUE;

    const BOOL result = visible_box(box);
    next_test = Device.dwFrame + (result ? ::Random.randI(5 * 2, 5 * 5) : 1);
    return result;
}

BOOL CHOM::visible(const sPoly& P) const
{
    if (!m_enabled)
        return TRUE;

    Fbox2 area;
    area.invalidate();
    float depth = flt_max;
    const Fmatrix& m = m_xform_01;
    for (const Fvector& p : P)
    {
        const float z = p.x * m._13 + p.y * m._23 + p.z * m._33 + m._43;
        if (z < EPS)
            return TRUE;
        const float iw = 1.f / (p.x * m._14 + p.y * m._24 + p.z * m._34 + m._44);
        area.modify(Fvector2{(p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41) * iw,
            (p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42) * iw});
        depth = std::min(depth, z * iw);
    }
    return !m_buffer.hidden(area.min.x, area.min.y, area.max.x, area.max.y, depth);
}

void CHOM::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    m_time.FrameEnd();
    font.OutNext("HOM:          %2.2fms, %u", m_time.result, m_time.count);
    font.OutNext("- visible:    %u", m_enabled ? m_buffer.triangles_drawn() : 0);
    font.OutNext("- total:      %zu", m_occluders.triangles().size());
    m_time.FrameStart();
}

#ifdef DEBUG
// The farthest depth of every tile as a plate before the camera. They are taken while the debug key is held and stay in the
// world once it is let go of.
void CHOM::draw_tiles()
{
    if (!ps_r2_ls_flags_ext.is(R_FLAGEXT_HOM_DEPTH_DRAW))
    {
        m_plates.clear();
        return;
    }

    if (bDebug)
    {
        m_plates.clear();
        const Fmatrix& project = Device.mProject;
        for (int row = 0; row != OcclusionBuffer::ROWS; ++row)
        {
            for (int column = 0; column != OcclusionBuffer::COLUMNS; ++column)
            {
                Plate& plate = m_plates.emplace_back();
                plate.depth = m_buffer.farthest(column, row);
                const float z = -project._43 / (project._33 - plate.depth);
                plate.half.set(z / project._11 / OcclusionBuffer::COLUMNS, z / project._22 / OcclusionBuffer::ROWS, 0.f);
                plate.place = Device.mInvView;
                Device.mInvView.transform_tiny(plate.place.c,
                    {plate.half.x * float(2 * column + 1 - OcclusionBuffer::COLUMNS),
                        plate.half.y * float(OcclusionBuffer::ROWS - 1 - 2 * row), z});
            }
        }
    }

    Device.SetNearer(TRUE);
    RCache.set_Shader(RImplementation.m_SelectionShader);
    for (Plate& plate : m_plates)
    {
        const float far_away = pow(plate.depth, 20.f);
        RCache.dbg_DrawOBB(plate.place, plate.half, color_xrgb(u32(255 * far_away), u32(255 * (1 - far_away)), 0));
    }
    Device.SetNearer(FALSE);
}

void CHOM::OnRender()
{
    draw_tiles();

    if (psDeviceFlags.is(rsOcclusionDraw))
    {
        if (m_enabled)
        {
            DEFINE_VECTOR(FVF::L, LVec, LVecIt);
            static LVec poly;
            static LVec line;
            poly.clear();
            line.clear();
            for (const OcclusionMesh::Triangle& triangle : m_occluders.triangles())
            {
                for (u32 i = 0; i != 3; ++i)
                {
                    const Fvector& from = m_occluders.points()[triangle.corner[i]];
                    poly.emplace_back().set(from, 0x80FFFFFF);
                    line.emplace_back().set(from, 0xFFFFFFFF);
                    line.emplace_back().set(m_occluders.points()[triangle.corner[(i + 1) % 3]], 0xFFFFFFFF);
                }
            }
            RCache.set_xform_world(Fidentity);
            // draw solid
            Device.SetNearer(TRUE);
            RCache.set_Shader(RImplementation.m_SelectionShader);
            RCache.set_c("tfactor", float(color_get_R(0x80FFFFFF)) / 255.f, float(color_get_G(0x80FFFFFF)) / 255.f, \
                float(color_get_B(0x80FFFFFF)) / 255.f, float(color_get_A(0x80FFFFFF)) / 255.f);
            RCache.dbg_Draw(gvk::PT_TRIANGLELIST, &*poly.begin(), poly.size() / 3);
            Device.SetNearer(FALSE);
            // draw wire
            if (bDebug)
            {
                RImplementation.rmNear(RCache);
            }
            else
            {
                Device.SetNearer(TRUE);
            }
            RCache.set_Shader(RImplementation.m_SelectionShader);
            RCache.set_c("tfactor", 1.f, 1.f, 1.f, 1.f);
            RCache.dbg_Draw(gvk::PT_LINELIST, &*line.begin(), line.size() / 2);
            if (bDebug)
            {
                RImplementation.rmNormal(RCache);
            }
            else
            {
                Device.SetNearer(FALSE);
            }
        }
    }
}
#endif
} // namespace xray::render

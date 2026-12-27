// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "EffectsWorld.h"

#include "EnvironmentFrame.h"
#include "IGame_Level.h"
#include "xr_collide_form.h"
#include "xrEffects/Program/Solid.h"

#include <bit>

namespace env
{
namespace
{
Fvector point(const float* const* const columns, const u32 lane) { return {columns[0][lane], columns[1][lane], columns[2][lane]}; }

void answer(float* const* const columns, const u32 lane, const Fvector& way)
{
    for (u32 i = 0; i < 3; ++i)
        if (columns[i])
            columns[i][lane] = way[i];
}
} // namespace

void EffectsWorld::cast(const effects::Question& question) const
{
    const auto put = [&](const u32 answer, const u32 lane, const auto value) {
        if (question.answers[answer])
            question.answers[answer][lane] = std::bit_cast<float>(value);
    };
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        put(0, lane, 0u);
        put(1, lane, 1.f);
        put(8, lane, 0);
        if (!question.asked[lane])
            continue;
        const Fvector from = point(question.arguments, lane), to = point(question.arguments + 3, lane);
        answer(question.answers + 2, lane, to);
        Fvector way = Fvector().sub(to, from);
        const float length = way.magnitude();
        if (!g_pWorld || length < EPS_S)
            continue;
        way.div(length);
        const bool objects = question.arguments[6][lane] != 0;
        CObjectSpace& space = g_pWorld->ObjectSpace;
        collide::rq_result hit;
        if (!space.RayPick(from, way, length, objects ? collide::rqtBoth : collide::rqtStatic, hit, nullptr))
            continue;
        const Fvector at = Fvector().mad(from, way, hit.range);
        Fvector normal;
        s32 material = 0;
        if (hit.O)
            normal = shape_normal(*hit.O, u16(hit.element), at, way);
        else
        {
            const CDB::TRI& triangle = space.GetStaticTris()[hit.element];
            const Fvector* const verts = space.GetStaticVerts();
            normal.mknormal(verts[triangle.verts[0]], verts[triangle.verts[1]], verts[triangle.verts[2]]);
            material = s32(triangle.face.material);
        }
        put(0, lane, ~0u);
        put(1, lane, hit.range / length);
        answer(question.answers + 2, lane, at);
        answer(question.answers + 5, lane, normal);
        put(8, lane, material);
    }
}

void EffectsWorld::find_solid(const Fmatrix& place, const std::array<u32, 3>& cells, const std::span<u32> bits) const
{
    const CDB::MODEL* const level = g_pWorld ? g_pWorld->ObjectSpace.GetStaticModel() : nullptr;
    if (!level)
        return;
    Fbox box;
    box.invalidate();
    for (u32 corner = 0; corner < 8; ++corner)
    {
        Fvector at;
        place.transform_tiny(at, Fvector().set(corner & 1 ? float(cells[0]) : 0.f, corner & 2 ? float(cells[1]) : 0.f, corner & 4 ? float(cells[2]) : 0.f));
        box.modify(at);
    }
    Fvector center, half;
    box.getcenter(center);
    box.getradius(half);
    CDB::COLLIDER found;
    found.box_query(CDB::OPT_FULL_TEST, level, center, half);
    Fmatrix to_cells;
    to_cells.invert_44(place);
    effects::Solid solid(cells, bits);
    const CDB::TRI* const triangles = level->get_tris();
    const Fvector* const points = level->get_verts();
    for (const CDB::RESULT& one : *found.r_get())
    {
        std::array<Fvector, 3> corners;
        for (u32 i = 0; i < 3; ++i)
            to_cells.transform_tiny(corners[i], points[triangles[one.id].verts[i]]);
        solid.add(corners);
    }
}

float EffectsWorld::exposure(const Fvector& point) const { return frame().WindExposure(point); }

void EffectsWorld::feel_wind(const effects::Question& question) const
{
    const EnvironmentFrame& now = frame();
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
        {
            const Fvector at = point(question.arguments, lane);
            const float exposure = now.WindExposure(at);
            answer(question.answers, lane, exposure == 0.f ? Fvector{} : now.wind.BreezeAt(at, 1.5f).mul(exposure));
        }
}

void EffectsWorld::feel_stir(const effects::Question& question) const
{
    const EnvironmentFrame& now = frame();
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
            answer(question.answers, lane, now.StirAt(point(question.arguments, lane)));
}

void EffectsWorld::feel_rain(const effects::Question& question) const
{
    if (!question.answers[0])
        return;
    const EnvironmentFrame& now = frame();
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
        {
            const Fvector at = point(question.arguments, lane);
            question.answers[0][lane] = now.rain.At(at) * now.openness.Sky(at);
        }
}

void EffectsWorld::ask_stirred(const effects::Question& question) const
{
    const EnvironmentFrame& now = frame();
    for (u32 lane = 0; lane < question.lanes; ++lane)
        question.answers[0][lane] = std::bit_cast<float>(
            question.asked[lane] && now.wind.sources.Reaches(point(question.arguments, lane), question.arguments[3][lane]) ? ~0u : 0u);
}
} // namespace env

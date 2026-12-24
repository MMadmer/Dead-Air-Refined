// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "StaticScene.h"

#include "FHierrarhyVisual.h"
#include "r__sector.h"
#include "xrCommon/xr_hash_map.h"

namespace xray::render
{
extern float r_ssaDISCARD;

namespace
{
// Below this volume of its sphere a leaf is not worth drawing past the distance.
struct Worth
{
    float volume, distance;
};
constexpr Worth worths[][5] =
{
    { { 10.f, 150.f }, { 100.f, 200.f }, { 500.f, 250.f }, { 2500.f, 350.f }, { 7000.f, 400.f } },
    { { 25.f, 50.f }, { 200.f, 150.f }, { 1000.f, 200.f }, { 2500.f, 300.f }, { 7000.f, 400.f } },
    { { 50.f, 50.f }, { 400.f, 150.f }, { 1500.f, 200.f }, { 5000.f, 300.f }, { 20000.f, 350.f } },
};

float reach_of(float radius, u32 quality)
{
    if (quality == geometry_optimization_off)
        return flt_max;
    const float volume = Fsphere{ {}, radius }.volume();
    for (const Worth& worth : worths[quality - 1])
    {
        if (volume < worth.volume)
            return _sqr(worth.distance);
    }
    return flt_max;
}
} // namespace

void StaticScene::clear()
{
    m_sectors.clear();
    m_changed.clear();
    m_outdated = true;
}

void StaticScene::flatten(const xr_vector<CSector*>& level)
{
    m_sectors.resize(level.size());
    xr_flat_hash_map<const dxRender_Visual*, std::pair<const Group*, u32>> known;
    for (size_t id = 0; id < level.size(); ++id)
    {
        dxRender_Visual* root = level[id]->root();
        if (!m_outdated && !std::ranges::contains(m_changed, root))
            continue;
        Sector& sector = m_sectors[id];

        // A leaf that stays keeps its verdict and its passage.
        const Sector last = std::exchange(sector, {});
        known.clear();
        for (const Group& group : last.groups)
        {
            for (u64 left = group.held & ~group.fresh; left; left &= left - 1)
            {
                const u32 i = u32(std::countr_zero(left));
                known.emplace(group.visuals[i], std::make_pair(&group, i));
            }
        }

        const auto add_parts = [&](auto&& self, const FHierrarhyVisual* of) -> void {
            for (dxRender_Visual* child : of->children)
            {
                if (child->Type == MT_HIERRARHY || child->Type == MT_LOD)
                    self(self, static_cast<FHierrarhyVisual*>(child));
                else
                    sector.parts.push_back({ child, 0 });
            }
        };
        const auto add_leaf = [&](dxRender_Visual* visual) {
            if (sector.groups.empty() || sector.groups.back().held == u64(-1))
                sector.groups.emplace_back();
            Group& group = sector.groups.back();
            const u32 i = u32(std::popcount(group.held));
            const u64 bit = u64(1) << i;
            const Fsphere& sphere = visual->vis.sphere;
            group.hold(i, sphere,
                visual->vis.box.is_valid() ? visual->vis.box : Fbox().setb(sphere.P, { sphere.R, sphere.R, sphere.R }));
            group.visuals[i] = visual;
            group.reach[i] = reach_of(sphere.R, m_quality);
            group.bulk[i] = sphere.R;
            if (visual->Type == MT_LOD)
            {
                // Its impostor and its parts are measured by themselves.
                group.bulk[i] = flt_max;
                group.impostors |= bit;
                group.first_part[i] = u32(sector.parts.size());
                add_parts(add_parts, static_cast<FHierrarhyVisual*>(visual));
                group.part_count[i] = u32(sector.parts.size()) - group.first_part[i];
            }
            if (const auto it = known.find(visual); it != known.end())
            {
                const auto& [from, k] = it->second;
                group.fresh &= ~bit;
                group.drawn |= (from->drawn >> k & 1) << i;
                group.fading |= (from->fading >> k & 1) << i;
                group.cover[i] = from->cover[k];
                group.since[i] = from->since[k];
            }
        };
        const auto walk = [&](auto&& self, dxRender_Visual* visual) -> void {
            switch (visual->Type)
            {
            case MT_HIERRARHY:
                for (dxRender_Visual* child : static_cast<FHierrarhyVisual*>(visual)->children)
                    self(self, child);
                break;
            case MT_SKELETON_ANIM:
            case MT_SKELETON_RIGID:
            case MT_PARTICLE_EFFECT:
            case MT_PARTICLE_GROUP:
                Msg("! [scene] sector %u holds a visual of type %u, which is not static: left out", u32(id), visual->Type);
                break;
            default: add_leaf(visual);
            }
        };
        if (root)
            walk(walk, root);
    }
    m_changed.clear();
    m_outdated = false;
}

void StaticScene::frame(const xr_vector<CSector*>& level)
{
    const u32 quality = std::min(ps_r_optimize_static, u32(geometry_optimization_high));
    const bool remeasure = std::exchange(m_quality, quality) != quality;
    if (remeasure)
    {
        for (Sector& sector : m_sectors)
            for (Group& group : sector.groups)
                for (u32 i = 0; i < Group::Size; ++i)
                    group.reach[i] = reach_of(group.radius[i], quality);
    }
    if (m_outdated || !m_changed.empty())
        flatten(level);

    // Past a gap or a leap of the camera nothing crossed its distance before the player's eyes.
    constexpr float leap = 8.f;
    const bool cut = Device.dwFrame - m_frame > 2 || m_camera.distance_to(Device.vCameraPosition) > leap;
    m_frame = Device.dwFrame;
    m_camera = Device.vCameraPosition;

    const LeafDistance distance{ m_camera, _sqr(Device.fFOV / 67.f), r_ssaDISCARD };
    for (Sector& sector : m_sectors)
    {
        for (Group& group : sector.groups)
        {
            if (cut)
            {
                group.fresh = group.held;
                group.fading = 0;
            }
            group.take(group.measure(distance), Device.fTimeGlobal, ps_r__fade_time);
        }
    }
}
} // namespace xray::render

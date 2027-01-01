// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectLights.h"

#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
namespace
{
struct LightsOfEffects
{
    float shortest, darkest, fade;
    u32 apart, most;

    void Read(const Tuning::Section& in)
    {
        in(shortest, "shortest", 1e-4f);
        in(darkest, "darkest", 1e-6f);
        in(fade, "fade", 0.f);
        in(apart, "apart");
        in(most, "most", 1, 2048);
    }
};
const Tuning::Table<LightsOfEffects> g_lights_of_effects{"engine_effect_lights"};

// A light by its number in the list, with what it is sorted by.
template <typename Key>
struct Numbered
{
    Key key;
    u32 light;

    auto operator<=>(const Numbered&) const = default;
};

float brightness_of(const Fvector& color) { return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z; }

// The cell of a light, whose size goes by its reach: only what reaches about as far is put together.
u64 cell_of(const EffectLight& light)
{
    const int size = std::ilogb(light.range);
    const float share = std::ldexp(1.f, -size + 1);
    const auto step = [&](const float at) { return u64(s64(std::floor(at * share))) & 0x7ffff; };
    return u64(size & 0x7f) << 57 | step(light.place.x) << 38 | step(light.place.y) << 19 | step(light.place.z);
}
} // namespace

void EffectLights::Take(const effects::Show& show, const Fvector& eye)
{
    m_all.clear();
    const LightsOfEffects tuned = *g_lights_of_effects;
    const auto records = show.records(effects::Shown::Light);
    for (const effects::Drawn& of : show.drawn(effects::Shown::Light))
        for (const effects::Record& record : records.subspan(of.first, of.count))
        {
            EffectLight light{record.place(), record.number(3), {record.number(4), record.number(5), record.number(6)}, record.number(7), record.number(8)};
            light.color.mul(of.fade);
            if (light.range > tuned.shortest && brightness_of(light.color) > tuned.darkest)
                m_all.push_back(light);
        }

    const ScratchScope scratch;
    if (m_all.size() > tuned.apart)
    {
        ScratchVector<Numbered<u64>> cells(scratch, m_all.size());
        for (u32 i = 0; i < m_all.size(); ++i)
            cells.push_back({cell_of(m_all[i]), i});
        std::sort(cells.begin(), cells.end());
        ScratchVector<EffectLight> together(scratch, m_all.size());
        for (size_t begin = 0, end; begin < cells.size(); begin = end)
        {
            EffectLight sum{};
            float weight = 0;
            for (end = begin; end < cells.size() && cells[end].key == cells[begin].key; ++end)
            {
                const EffectLight& one = m_all[cells[end].light];
                const float share = brightness_of(one.color);
                weight += share;
                sum.place.mad(one.place, share);
                sum.color.add(one.color);
                sum.falloff += one.falloff * share;
                sum.volumetric += one.volumetric * share;
                sum.range = std::max(sum.range, one.range);
            }
            sum.place.div(weight);
            sum.falloff /= weight;
            sum.volumetric /= weight;
            together.push_back(sum);
        }
        m_all.assign(together.begin(), together.end());
    }
    const u32 most = tuned.most;
    if (m_all.size() <= most)
        return;

    ScratchVector<Numbered<float>> order(scratch, m_all.size());
    for (u32 i = 0; i < m_all.size(); ++i)
    {
        const EffectLight& light = m_all[i];
        const float away = std::max(light.place.distance_to(eye) - light.range, 0.5f * light.range);
        order.push_back({brightness_of(light.color) * _sqr(light.range / away), i});
    }
    std::nth_element(order.begin(), order.begin() + most, order.end(), std::greater<>());
    // The last ones fade out: none of them goes out at once.
    const float least = order[most].key;
    ScratchVector<EffectLight> kept(scratch, most);
    for (u32 i = 0; i < most; ++i)
    {
        EffectLight& light = kept.emplace_back(m_all[order[i].light]);
        light.color.mul(std::min(tuned.fade * (1.f - least / order[i].key), 1.f));
    }
    m_all.assign(kept.begin(), kept.end());
}
} // namespace xray::render

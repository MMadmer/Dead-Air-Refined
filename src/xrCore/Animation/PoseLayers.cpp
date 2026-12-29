// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/PoseLayers.h"
#include "Include/xrRender/animation_blend.h"

#include <algorithm>
#include <atomic>
#include <tuple>

namespace poses
{
namespace
{
LayerId next_layer_id()
{
    static std::atomic<LayerId> last{};
    LayerId id = ++last;
    while (!id)
        id = ++last;
    return id;
}

bool comes_before(const Layer& a, const Layer& b)
{
    return std::tie(a.bone, a.kind, a.order) < std::tie(b.bone, b.kind, b.order);
}

bool places(const LayerKind kind) { return kind == LayerKind::ModelPlace || kind == LayerKind::ParentPlace; }
} // namespace

float Layer::share() const
{
    if (weight_by == LayerWeight::Constant)
        return weight;
    const CBlend* const plays = motion.get();
    const float passed = plays && plays->timeTotal > 0.f ? clampr(plays->timeCurrent / plays->timeTotal, 0.f, 1.f) : 1.f;
    return weight * (weight_by == LayerWeight::RisesWithMotion ? passed : 1.f - passed);
}

LayerId LayerStack::add(const Layer& layer, const u16 bone_count)
{
    if (layer.bone >= bone_count)
        return 0;
    const auto at = std::upper_bound(m_layers.begin(), m_layers.end(), layer, comes_before);
    const LayerId id = next_layer_id();
    m_ids.insert(m_ids.begin() + (at - m_layers.begin()), id);
    m_layers.insert(at, layer);
    m_first.resize(size_t(bone_count) + 1);
    index();
    return id;
}

size_t LayerStack::find(const LayerId id) const
{
    return size_t(std::find(m_ids.begin(), m_ids.end(), id) - m_ids.begin());
}

void LayerStack::set(const LayerId id, const Fmatrix& value)
{
    if (const size_t at = find(id); at < m_layers.size())
        m_layers[at].value = value;
}

void LayerStack::weigh(const LayerId id, const LayerWeight by, const BlendRef& motion)
{
    if (const size_t at = find(id); at < m_layers.size())
    {
        m_layers[at].weight_by = by;
        m_layers[at].motion = motion;
    }
}

void LayerStack::weigh(const LayerId id, const float weight)
{
    if (const size_t at = find(id); at < m_layers.size())
    {
        m_layers[at].weight_by = LayerWeight::Constant;
        m_layers[at].weight = weight;
    }
}

void LayerStack::remove(LayerId& id)
{
    if (const size_t at = find(id); at < m_layers.size())
    {
        m_layers.erase(m_layers.begin() + at);
        m_ids.erase(m_ids.begin() + at);
        index();
    }
    id = 0;
}

void LayerStack::clear()
{
    m_layers.clear();
    m_ids.clear();
}

void LayerStack::tell(PoseStamp& stamp) const
{
    for (const Layer& layer : m_layers)
    {
        stamp.add(layer.bone);
        stamp.add(u8(layer.kind));
        stamp.add(layer.share());
        stamp.add(layer.value);
        if (layer.kind == LayerKind::MotionTurn)
            stamp.add(layer.motion);
    }
}

void LayerStack::index()
{
    size_t at = 0;
    for (size_t bone = 0; bone < m_first.size(); ++bone)
    {
        while (at < m_layers.size() && m_layers[at].bone < bone)
            ++at;
        m_first[bone] = u16(at);
    }
}

bool cover(const std::span<const Layer> layers, const u16 bone)
{
    return std::any_of(layers.begin(), layers.end(),
        [bone](const Layer& layer) { return layer.bone == bone && places(layer.kind) && layer.share() >= 1.f; });
}

void apply(const std::span<const Layer> layers, const u16 bone, const Fmatrix& parent, Fmatrix& place)
{
    for (const Layer& layer : layers)
    {
        if (layer.bone != bone || layer.kind == LayerKind::MotionTurn)
            continue;
        const float share = layer.share();
        if (share <= 0.f)
            continue;
        if (places(layer.kind))
        {
            Fmatrix stand = layer.value;
            if (layer.kind == LayerKind::ParentPlace)
                stand.mul_43(parent, layer.value);
            blend(place, stand, share);
            continue;
        }
        if (layer.kind == LayerKind::ModelShift)
        {
            place.c.mad(layer.value.c, share);
            continue;
        }

        Fmatrix turn = layer.value;
        if (share < 1.f)
            blend(turn.identity(), layer.value, share);
        const Fvector position = place.c;
        if (layer.kind == LayerKind::ModelTurn)
            place.mulA_43(turn);
        else
            place.mulB_43(turn);
        place.c = position;
    }
}

void blend(Fmatrix& place, const Fmatrix& towards, const float share)
{
    if (share >= 1.f)
    {
        place = towards;
        return;
    }
    Fquaternion from, to, between;
    from.set(place);
    to.set(towards);
    between.slerp(from, to, share);
    place.mk_xform(between, Fvector().lerp(place.c, towards.c, share));
}
} // namespace poses

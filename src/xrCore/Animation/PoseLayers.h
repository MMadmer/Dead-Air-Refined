// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Blends.h"
#include "xrCore/Animation/PoseStamp.h"
#include "xrCore/xrCore.h"

#include <span>

// What stands over the motions of a skeleton, declared bone by bone: the place a bone is put, the turn the game gives
// it. The skeleton applies it whenever it makes a pose, from the root down, so the bones below follow; who declared a
// layer only renews its value. On one bone every place comes before every shift, every shift before every turn and the
// turns about the model's axes before those about the bone's own; among equals the lesser order comes first, then the one
// declared earlier. The body the physics moves the bone by comes after them all (CBoneInstance::link_body).
namespace poses
{
enum class LayerKind : u8
{
    MotionTurn, // one motion turns the bone by this value and not by its keys
    ModelPlace, // the bone stands at this place of the model
    ParentPlace, // the bone stands at this place of its parent
    ModelShift, // the bone moves by the way of this value, along the axes of the model
    ModelTurn, // the bone turns where it stands, about the axes of the model
    BoneTurn, // the bone turns where it stands, about its own axes
};

// A motion that is gone has ended.
enum class LayerWeight : u8
{
    Constant,
    RisesWithMotion, // from nothing to the whole over the length of a motion
    FallsWithMotion,
};

struct Layer
{
    u16 bone{u16(-1)};
    LayerKind kind{LayerKind::ModelTurn};
    LayerWeight weight_by{LayerWeight::Constant};
    u8 order{};
    float weight{1.f};
    BlendRef motion; // of the skeleton the layer is declared on: the one that is turned, or that weighs
    Fmatrix value{Fidentity};

    float share() const;
};

// Zero is no layer. A number is never given twice, so one that outlived its skeleton or its layers changes nothing.
using LayerId = u32;

class LayerStack
{
public:
    // Zero when the model has no such bone.
    LayerId add(const Layer& layer, u16 bone_count);
    void set(LayerId id, const Fmatrix& value);
    void weigh(LayerId id, LayerWeight by, const BlendRef& motion);
    void weigh(LayerId id, float weight);
    void remove(LayerId& id);
    void clear();

    std::span<const Layer> all() const { return m_layers; }
    std::span<const Layer> of(u16 bone) const
    {
        if (m_layers.empty())
            return {};
        return {m_layers.data() + m_first[bone], size_t(m_first[bone + 1] - m_first[bone])};
    }
    // What the layers do to a pose of this moment.
    void tell(PoseStamp& stamp) const;

private:
    size_t find(LayerId id) const;
    void index();

    // By bone and by what comes first on it.
    xr_vector<Layer> m_layers;
    xr_vector<LayerId> m_ids;
    xr_vector<u16> m_first; // of every bone, and the end
};

// The bones of a list of layers may differ: only those of this one count.
// The motions are hidden whole, so they need not be sampled.
bool cover(std::span<const Layer> layers, u16 bone);
void apply(std::span<const Layer> layers, u16 bone, const Fmatrix& parent, Fmatrix& place);
// From one place towards another, the turn along the shortest way.
void blend(Fmatrix& place, const Fmatrix& towards, float share);
} // namespace poses

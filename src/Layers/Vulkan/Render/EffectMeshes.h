// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Particles that are models: every part of a model goes out as one call for all particles of a renderer, in every view that
// sees them (MeshCloud.h).
#pragma once

#include "EffectCard.h"
#include "MeshCloud.h"
#include "MeshPoses.h"
#include "da_snow_gpu.h"
#include "xrEffects/Play/Show.h"

namespace xray::render
{
struct R_dsgraph_structure;

class EffectMeshes
{
    // da_effect_meshes.h
    struct Draw
    {
        u32 light[3];
        float fade;
        float seconds;
        u32 models;
        u32 unused[2];
    };
    static_assert(sizeof(Draw) == 32);

    struct Models
    {
        std::weak_ptr<const effects::Effect> of;
        std::vector<std::unique_ptr<MeshPoses>> all;
        float reach = 0; // of the largest from its middle
    };
    // Those who are drawn in one call: of one model, in one pose, with the same detail, all in the main view or all past it.
    struct Group
    {
        u32 key; // the model, the pose, the view and the size
        u32 count, first; // of the order
        float largest;    // of the scales
        float size;       // of the greatest on the screen
        Fsphere greatest;
        Fbox places;
    };
    // Where the light of the sky is measured for the meshes of one renderer.
    class Body;
    struct Lit
    {
        std::unique_ptr<Body> body;
        bool shown;
    };
    struct Shown
    {
        std::unique_ptr<MeshCloud> cloud;
        Body* body;
        bool in_hand;
        bool in_main, in_others; // the views it is drawn in
    };

    std::unordered_map<const effects::Renderer*, Models> m_models;
    std::map<std::tuple<u32, u32, const effects::Renderer*>, Lit> m_lit;
    std::vector<Shown> m_clouds;
    u32 m_shown = 0;
    std::vector<Draw> m_draws;
    std::vector<u32> m_order;
    // Of one renderer: the groups somebody is in, those by their keys, and by every key there may be the number of its group, 0 for none.
    std::vector<Group> m_groups;
    std::vector<u32> m_by_key, m_numbers;
    std::vector<u32> m_group_of; // of each of its records
    std::vector<SkinPlace> m_stands; // of the parts of a model in one pose
    std::vector<EffectCard::MeshDrawing> m_card_drawings;
    std::vector<EffectCard::MeshPart> m_card_parts;
    u32 m_instances = 0; // of the processor's, those of the card follow
    u32 m_records_count = 0;
    const effects::Show* m_show = nullptr;

    da_snow_gpu::Compute m_pass;
    da_snow_gpu::Buffer m_draws_buffer, m_records, m_order_buffer;
    EffectCard::Words m_made;

    const Models& models_of(const effects::Drawn& drawn);
    // The next cloud: a part of a model. None when it cannot be drawn.
    MeshCloud* next(const MeshPoses::Part& part, float size, const xr_vector<Fmatrix>* bones, const SkinPlace& skin, const effects::Drawn& of, const Fbox& box, const Fsphere& greatest, Body* body);
    void take(const effects::Drawn& of, const Models& models, u32& may, Body* body);

public:
    // Of a record with a turn and three sizes, which `share` makes smaller.
    static Fmatrix place_of(const effects::Record& record, float share);

    EffectMeshes();
    ~EffectMeshes();

    bool Create();
    void Destroy();
    // Without a card its particles are not shown.
    void Take(const effects::Show& show, EffectCard* card, float dt);
    // Before the video card draws them: those of the processor, then its own.
    void Expand(CBackend& cmd_list);
    bool ExpandCard(CBackend& cmd_list, EffectCard& card) const;
    bool HasCard() const { return !m_card_drawings.empty(); }
    void List(R_dsgraph_structure& graph) const;
};
} // namespace xray::render

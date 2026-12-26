// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The particles that live on the video card (xrEffects/Card): their memory, their kernels, and the frame's work with them.
// It needs the device and a few shaders, not the rest of the renderer.
#pragma once

#include "xrEffects/Card/Keeper.h"

#include <array>
#include <deque>
#include <functional>
#include <mutex>

namespace xray::render
{
class EffectCard
{
public:
    // Words in the memory of the card.
    struct Words
    {
        gvk::Buffer* buffer = nullptr;
        gvk::ShaderResourceView* read = nullptr;
        gvk::UnorderedAccessView* write = nullptr;
        u32 capacity = 0;

        ~Words() { drop(); }
        void drop();
        // What was in it goes over into the greater one when it is `kept`.
        bool reserve(gvk::Context* context, u32 words, bool kept = false, u32 more_uses = 0);
        void upload(gvk::Context* context, const void* data, u32 words, u32 at = 0) const;
    };

    // What particles may ask the world about: the last frame's geometry with the camera it was drawn with, and the moved air.
    struct Surroundings
    {
        gvk::ShaderResourceView *scene = nullptr, *air = nullptr; // card::Scene and card::Air; none is known without them
        Fmatrix view, project;
        u32 width = 0, height = 0;
        Fvector4 air_place{};
    };

private:
    // What a kernel reads of a frame.
    struct Papers
    {
        Words entries, orders, words;

        template <typename Of>
        bool upload(gvk::Context* context, const Of& book, std::span<const u32> orders);
    };
    struct Answer
    {
        gvk::Buffer* buffer = nullptr;
        u32 capacity = 0, count = 0; // states
        u32 round = 0;
        bool under_way = false;
    };

    // Of the drawings of a sight, for da_effect_card_sprites.cs and da_effect_card_args.cs.
    struct Spread
    {
        u32 records, keys, counter, vertices;
    };
    struct Piece
    {
        u32 counter, before, vertex, most;
    };
    struct Shaders
    {
        gvk::ComputeShader *count = nullptr, *rows = nullptr, *move = nullptr; // da_effect_sort_*.cs
        gvk::ComputeShader *sprites = nullptr, *args = nullptr;                // da_effect_card_*.cs
        gvk::ComputeShader *meshes = nullptr, *mesh_args = nullptr;
        gvk::ComputeShader *strand_keys = nullptr, *strand_sums = nullptr, *strand_scan = nullptr, *strands = nullptr, *strand_args = nullptr; // da_effect_strand*.cs
    } m_shaders;

    std::mutex m_lock;
    std::deque<gvk::ComputeShader*> m_kernels;
    Papers m_book, m_sight;
    Words m_tables, m_ground, m_states, m_counts, m_told, m_records, m_seen, m_keys, m_other_keys, m_sort_counts, m_papers, m_pieces, m_args;
    Words m_mesh_papers, m_mesh_parts, m_mesh_counts, m_mesh_args;
    Words m_strand_keys, m_strand_papers, m_strand_sums, m_strand_pieces, m_strand_args;
    u32 m_tables_count = 0;
    Surroundings m_around;
    gvk::SamplerState* m_linear = nullptr;
    std::array<Answer, 4> m_answers;
    u32 m_next_answer = 0;
    bool m_is_made = false;

    void make(u32 kernel);
    gvk::ComputeShader* kernel(u32 number);
    static bool run(gvk::Context* context, gvk::ComputeShader* shader, std::initializer_list<gvk::ShaderResourceView*> reads,
        std::initializer_list<gvk::UnorderedAccessView*> writes, const std::array<u32, 4>& constants, u32 groups);
    static bool reserve_args(gvk::Context* context, Words& args, u32 draws);
    // By the lowest `bits` of the keys, the smallest first; equal ones stay in their order.
    bool sort(gvk::Context* context, Words& keys, u32 count, u32 bits);
    void go_over(gvk::Context* context, const Papers& papers, std::span<const effects::card::Dispatch> dispatches, const std::array<const Words*, 5>& writes);
    void ask(gvk::Context* context, u32 round, u32 states);

public:
    EffectCard() = default;
    EffectCard(const EffectCard&) = delete;
    EffectCard& operator=(const EffectCard&) = delete;
    ~EffectCard() { Destroy(); }

    static constexpr u32 quads_in_piece = 4096; // what a draw takes: the indices of the renderer have sixteen bits
    static constexpr u32 args_bytes = 20;       // of an indirect draw

    // The shader of a file, for as long as this lives; null when there is none.
    using FindShader = std::function<gvk::ComputeShader*(pcstr name)>;
    // From here on each kernel is made on the thread that makes its effect. False when a shader is missing.
    bool Create(const FindShader& find);
    void Destroy();

    // For the rounds from here on.
    void Surround(const Surroundings& around) { m_around = around; }
    // How many there are, of the latest frame the card is through with.
    void Hear(gvk::Context* context, effects::card::Keeper& keeper);
    // What is in the book is done.
    bool Run(gvk::Context* context, effects::card::Keeper& keeper);
    // Records of what is seen, in the order they are drawn.
    bool Look(gvk::Context* context, const effects::card::Sight& sight);
    // The vertices of the sprites among them, four each, behind those of the first `behind` sprites, and the arguments of their draws.
    // Each drawing has its place in them whether anything of it is seen or not: its draws follow those of the drawings before it.
    bool Expand(gvk::Context* context, const effects::card::Sight& sight, std::span<const u32> drawings, gvk::ShaderResourceView* draws,
        gvk::UnorderedAccessView* vertices, u32 behind);
    static u32 DrawsOf(const effects::card::Drawing& drawing) { return (drawing.room + quads_in_piece - 1) / quads_in_piece; }
    // Room for the arguments of the draws. The threads of the shadows record those before anything is expanded: a frame has it first of all.
    bool ReserveDraws(gvk::Context* context, u32 draws) { return reserve_args(context, m_args, draws); }
    bool ReserveMeshDraws(gvk::Context* context, u32 draws) { return reserve_args(context, m_mesh_args, draws); }
    // Of a frame that could not be expanded.
    void DrawNothing(gvk::Context* context) const;
    gvk::Buffer* Arguments() const { return m_args.buffer; }

    // Particles that are models: a drawing of the sight, and the first instance of its first model. Each model has as much room
    // as the drawing.
    struct MeshDrawing
    {
        u32 number, models, first;
    };
    // A part of a model, one draw.
    struct MeshPart
    {
        u32 drawing, model; // of the mesh drawings
        u32 indices, first_index, first_vertex;
    };
    // MeshInstance (MeshCloud.h) of each that is seen, behind the first `behind`, and the arguments of the draws of the parts.
    bool ExpandMeshes(gvk::Context* context, const effects::card::Sight& sight, std::span<const MeshDrawing> drawings, std::span<const MeshPart> parts,
        gvk::ShaderResourceView* draws, gvk::UnorderedAccessView* instances, u32 behind);
    gvk::Buffer* MeshArguments() const { return m_mesh_args.buffer; }

    // Ribbons through particles: a drawing of the sight, which of the draws it is and its first quad.
    struct RibbonDrawing
    {
        u32 number, draw, first;
        effects::RibbonShape shape;
    };
    // Who looks at them.
    struct Eye
    {
        Fvector position;
        float size_at_one;
        Fvector forward;
        float unused;
    };
    // How many quads there is room for: a ribbon that bends on and on loses the last of them.
    static u32 QuadsOf(const effects::card::Drawing& drawing, const effects::RibbonShape& shape) { return drawing.room * shape.turns * (shape.steps ? shape.steps : 4); }
    static u32 RibbonDrawsOf(const u32 quads) { return (quads + quads_in_piece - 1) / quads_in_piece; }
    bool ReserveRibbonDraws(gvk::Context* context, u32 draws) { return reserve_args(context, m_strand_args, draws); }
    // Their vertices, four for each quad, behind those of the first `behind`, and the arguments of their draws.
    bool ExpandRibbons(gvk::Context* context, const effects::card::Sight& sight, std::span<const RibbonDrawing> drawings, u32 draws_count, const Eye& eye,
        gvk::ShaderResourceView* draws, gvk::UnorderedAccessView* vertices, u32 behind);
    gvk::Buffer* RibbonArguments() const { return m_strand_args.buffer; }

    const Words& Records() const { return m_records; }
    const Words& Seen() const { return m_seen; } // how many records there are of each drawing
    const Words& Keys() const { return m_keys; }
    const Words& Ground() const { return m_ground; }
    const Words& States() const { return m_states; }
};
} // namespace xray::render

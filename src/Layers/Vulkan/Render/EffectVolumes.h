// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is drawn of the grids of effects. A volume: the cells become textures, the light goes through them, and a compute pass
// marches the rays of the picture's part that the grid is in. A sheet: a cloth of triangles over a flat grid, with any shader a
// level has.
#pragma once

#include "EffectCard.h"
#include "FBasicVisual.h"
#include "da_snow_gpu.h"

namespace xray::render
{
struct R_dsgraph_structure;

class EffectVolumes
{
public:
    // What a sheet is drawn with.
    struct Cloth
    {
        ref_shader shader;
        u32 cull = 0;
    };
    using FindCloth = std::function<Cloth(const effects::Drawn& drawn)>;

private:
    template <typename Of>
    struct Texture
    {
        Of* made = nullptr;
        gvk::ShaderResourceView* read = nullptr;
        gvk::UnorderedAccessView* write = nullptr;
        void drop();
    };
    using Cells = Texture<gvk::Texture3D>;
    using Picture = Texture<gvk::Texture2D>;

    class Pass;
    class Volume;
    class Sheet;

    std::unique_ptr<Pass> m_fill, m_light, m_mix, m_march, m_weave;
    ref_shader m_paper; // a volume's rays into the picture
    ref_geom m_quad;
    // One set for all volumes: each fills the corner it needs right before it is drawn.
    std::array<u32, 3> m_size{}, m_glows_size{};
    Cells m_dense, m_filled, m_lit, m_mixed, m_glows;
    u32 m_width = 0, m_height = 0;
    Picture m_rays, m_depths;

    std::vector<std::unique_ptr<Volume>> m_volumes;
    std::vector<std::unique_ptr<Sheet>> m_sheets;
    u32 m_volumes_count = 0, m_sheets_count = 0;
    const effects::Show* m_show = nullptr;
    const EffectCard* m_card = nullptr;
    u32 m_field_records = 0, m_sheet_records = 0; // of the processor
    da_snow_gpu::Buffer m_fields, m_cloths;
    bool m_has_card = false, m_is_ready = false;

    gvk::Buffer* m_vertices = nullptr;
    gvk::UnorderedAccessView* m_vertices_write = nullptr;
    u32 m_quads_room = 0;
    ref_geom m_geometry;

    static bool create(Cells& cells, std::array<u32, 3> size, gvk::Format format);
    static bool create(Picture& picture, u32 width, u32 height, gvk::Format format);
    bool reserve_cells(const std::array<u32, 3>& size);
    bool reserve_glows(const std::array<u32, 3>& size);
    bool reserve_picture(u32 width, u32 height);
    bool reserve_quads(u32 quads);
    void drop_quads();
    void draw(CBackend& cmd_list, const Volume& volume);

public:
    EffectVolumes();
    ~EffectVolumes();
    bool Create();
    void Destroy();

    void Take(const effects::Show& show, const EffectCard* card, const FindCloth& find);
    // Whether the card has to make records of its grids.
    bool HasCard() const { return m_has_card; }
    // The vertices of the sheets, before anything draws; of the card once its records are made.
    void Expand(CBackend& cmd_list, bool card_is_done);
    void List(R_dsgraph_structure& graph) const;
};
} // namespace xray::render

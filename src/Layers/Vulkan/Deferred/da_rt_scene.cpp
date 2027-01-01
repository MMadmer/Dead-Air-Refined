// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ray tracing scene (docs/dead-air/render-features/raytracing.md 3.3-3.4, 3.8): the level walk, the
// acceleration structures and the geometry and instance tables the passes read.
//
// The static world (level meshes by 256 m cell and class, multiple-use models) is collected on the
// CPU (at the end of the load when an effect is on, else on the first frame that wants one) and
// built on the first frame that needs it: bottom-level structures in scratch batches of at most 64 MB,
// compacted after one wait, one top-level structure over them. With every effect off neither exists.
// While occlusion or reflections run, moving rigid objects and the nearest characters (the frame's skinned
// vertices of Render/Skinning.h, refitted every frame, rebuilt every 30) join a top-level structure rebuilt every
// frame. Shadow rays never see anything that moves or sways (instance masks). The GPU objects are the
// lane's (da_rt_native.cpp).

#include "stdafx.h"
#include "xrCommon/xr_hash.h"
#include "xrCommon/xr_hash_map.h"

#include "da_rt.h"
#include "da_rt_device.h"

#include "Layers/Vulkan/Render/FHierrarhyVisual.h"
#include "Layers/Vulkan/Render/FLOD.h"
#include "Layers/Vulkan/Render/FProgressive.h"
#include "Layers/Vulkan/Render/FTreeVisual.h"
#include "Layers/Vulkan/Render/LightTrack.h"
// The skeleton headers narrow size_t in inline code (C4267).
#include "Layers/Vulkan/Render/FSkinned.h"
#include "Layers/Vulkan/Render/SkeletonCustom.h"
#include "Layers/Vulkan/Render/r__sector.h"
#include "Layers/Vulkan/Render/da_reeds.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_veg_internal.h"
#include "Layers/Vulkan/Render/da_voxel.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "xrCore/FMesh.hpp"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"
#include "xrEngine/CustomHUD.h"
#include "xrVoxel/xrVoxel.h"
#include "Layers/Vulkan/Core/gvk_memory.h"

namespace xray::render
{
// The protected part of the engine's visuals the scene reads (a pointer to a member named through a derived class): the
// slide windows of a progressive mesh.
struct DaRtProgressiveAccess : FProgressive
{
    static const FSlideWindowItem& windows(const FProgressive& v) { return v.*(&DaRtProgressiveAccess::nSWI); }
};

namespace
{
// ---- records shared with rt/rt_geometry.hlsli ---------------------------------------------------

struct DaRtGeometryRecord
{
    u32 vb, vb_offset, ib, ib_offset, layout, layout2, albedo, flags;
};
static_assert(sizeof(DaRtGeometryRecord) == 32);

struct DaRtInstanceRecord
{
    float root_y, hemi_scale, hemi_bias;
    u32 flags;
};
static_assert(sizeof(DaRtInstanceRecord) == 16);

constexpr u32 kNone = ~0u;
constexpr u32 kGeomAlpha = 0x1, kGeomEmissive = 0x2, kGeomAbsolute = 0x4, kGeomIndex32 = 0x8;
// kInstPlant: a tree or a bush of da_trees.cpp (bits 8..15 its species' row of the tables + 1, 16..23 its own days early
// or late, 24..27 its spring lead, 28..31 its youth); kInstRed: a Red Forest pine; kInstDead: a dead one.
constexpr u32 kInstTrunk = 0x1, kInstTree = 0x2, kInstPlant = 0x4, kInstRed = 0x8, kInstDead = 0x10;
constexpr u32 kInstanceDynamic = 0x800000u;
constexpr u32 kInstanceStill = 0x400000u; // its record is in the per-frame table, yet it never moves
enum : u8
{
    kMaskStatic = 0x01,
    kMaskStaticAlpha = 0x02,
    kMaskFoliage = 0x04,
    kMaskTrunk = 0x08,
    kMaskDynamic = 0x10,
    kMaskSkinned = 0x20,
    kMaskNoShadow = 0x40,
    kMaskActor = 0x80, // the player's first-person shadow model (rt_common.hlsli RT_MASK_ACTOR)
};
enum : u32
{
    kTcNone,
    kTcShort2Frac,
    kTcShort4Tree,
    kTcFloat2,
    kTcShort2,
};
enum : u32
{
    kNormalNone,
    kNormalColor,
    kNormalFloat3,
    kNormalUnorm10,
    kNormalVoxel, // a vertex of the voxel terrain as a whole (rt_geometry.hlsli rt_vertex)
    kNormalLeaf,  // of a plant's foliage, as a whole too
    kNormalWood,  // of a plant's wood
    kNormalReed,  // of a clump of reeds
};

// A vertex of a skeleton's part (SkinVertex.h SkinnedVertex), without the stride: float3 position, the normal in ten bits
// an axis, float2 texcoord.
constexpr u32 kSkinnedLayout = (12u << 8) | (24u << 16) | (kTcFloat2 << 24) | (kNormalUnorm10 << 28);

struct RtSceneLimits
{
    float cell_size{}; // of the static world: the meshes of a cell share a structure
    // What a scene leaves free of the budget. The budget is what the system grants this process already, past what the
    // desktop and the other programs hold, and the build's scratch and uncompacted structures go back after it: on a card of
    // 8 GB at 1440p the level's textures and targets take 6.7 GB of the 7.25 GB granted, and a reserve of 512 MB kept the
    // 170 MB a scene takes out of it.
    u32 memory_reserve{};
    // An update keeps the tree the last full build chose, and moved boxes only grow its nodes: the most of them in a row,
    // of the whole scene and of a character.
    u32 scene_updates{}, character_updates{};
    u32 kept{}; // frames a moving object's structure outlives its last use
    u32 least_texture{}; // the chain of a texture the rays read never goes below it: a reflection of what no pass draws stays sharp
    float bare_crown{}; // a crown with no larger share of its leaves is there for no ray
    float object_hemi{}; // the sky's light on a moving object without a light track

    void Read(const Tuning::Section& in)
    {
        in(cell_size, "cell_size", 16.f);
        in(memory_reserve, "memory_reserve");
        in(scene_updates, "scene_updates");
        in(character_updates, "character_updates");
        in(kept, "kept");
        in(least_texture, "least_texture", 1u);
        in(bare_crown, "bare_crown");
        in(object_hemi, "object_hemi");
    }
    u64 reserve() const { return u64(memory_reserve) << 20; }
};
const Tuning::Table<RtSceneLimits> g_rt_scene_limits{"engine_ray_tracing_scene"};

constexpr u64 kScratchBatch = 64ull << 20;
constexpr u32 kMaxDynamicInstances = 512;
constexpr u32 kMaxTerrainInstances = 2048; // the voxel terrain's chunks
constexpr u64 kDynamicScratch = 32ull << 20;
// Structures and scratch regions start at 256 bytes (Vulkan asks 256 at most).
constexpr u64 kAsAlign = 256;

u64 da_align(u64 value, u64 alignment) { return (value + alignment - 1) & ~(alignment - 1); }

// ---- one mesh as the walk found it ------------------------------------------------------------

struct DaRtMesh
{
    gvk::Buffer* vb{};
    u32 vb_offset{}; // bytes to vertex 0
    u32 stride{};
    u32 vertex_count{};
    gvk::Buffer* ib{};
    u32 ib_offset{}; // bytes to the first index
    u32 index_count{};
    // What stands at those places (GeometryPool.h): a page gives a place to another mesh once the first is gone.
    u32 vb_serial{}, ib_serial{};
    u32 layout{}, layout2{0xFFFFu};
    ref_texture albedo;
    u32 flags{}; // kGeom*
    // A plant's crown: its leaves' records and the first triangle's; a clump of reeds: the grass's tables.
    gvk::Buffer* leaves{};
    u32 leaf0{};
};

struct DaRtMeshKey
{
    const void* vb;
    const void* ib;
    u32 vb_offset, stride, vertex_count, ib_offset, index_count, flags, vb_serial, ib_serial;
    bool operator==(const DaRtMeshKey& o) const { return !memcmp(this, &o, sizeof(*this)); }
};
static_assert(sizeof(DaRtMeshKey) == 48); // no padding: compared and hashed as bytes
struct DaRtMeshKeyHash
{
    size_t operator()(const DaRtMeshKey& k) const { return xr_hash_bytes(&k, sizeof(k)); }
};

DaRtMeshKey da_rt_key(const DaRtMesh& m)
{
    DaRtMeshKey k{};
    k.vb = m.vb;
    k.ib = m.ib;
    k.vb_offset = m.vb_offset;
    k.stride = m.stride;
    k.vertex_count = m.vertex_count;
    k.ib_offset = m.ib_offset;
    k.index_count = m.index_count;
    k.flags = m.flags;
    k.vb_serial = m.vb_serial;
    k.ib_serial = m.ib_serial;
    return k;
}

// The decode of an engine vertex declaration (rt/rt_geometry.hlsli): a FLOAT3 position at 0 is
// required, the normal and the first texture coordinate are found by usage.
bool da_rt_layout(const SGeometry* geom, u32& layout, u32& layout2)
{
    if (!geom || !geom->dcl || !geom->vb_stride || geom->vb_stride > 255 || geom->vb_stride % 4)
        return false;
    u32 normal_off = 0xFF, normal_kind = kNormalNone, tc_off = 0xFF, tc_kind = kTcNone, t_off = 0xFF, b_off = 0xFF;
    bool position = false;
    u32 tc_type = kNone;
    for (const VertexElement& e : geom->dcl->dcl_code)
    {
        if (e.Stream == 0xFF)
            break;
        if (e.Stream != 0)
            continue;
        switch (e.Usage)
        {
        case gvk::DECLUSAGE_POSITION:
            position = e.UsageIndex == 0 && e.Offset == 0 && e.Type == gvk::DECLTYPE_FLOAT3;
            break;
        case gvk::DECLUSAGE_NORMAL:
            normal_off = e.Offset;
            normal_kind = e.Type == gvk::DECLTYPE_COLOR ? kNormalColor : e.Type == gvk::DECLTYPE_FLOAT3 ? kNormalFloat3 : kNormalNone;
            break;
        case gvk::DECLUSAGE_TANGENT:
            if (e.Type == gvk::DECLTYPE_COLOR)
                t_off = e.Offset;
            break;
        case gvk::DECLUSAGE_BINORMAL:
            if (e.Type == gvk::DECLTYPE_COLOR)
                b_off = e.Offset;
            break;
        case gvk::DECLUSAGE_TEXCOORD:
            if (e.UsageIndex == 0)
            {
                tc_off = e.Offset;
                tc_type = e.Type;
            }
            break;
        default: break;
        }
    }
    if (!position)
        return false;
    switch (tc_type)
    {
    case gvk::DECLTYPE_SHORT2: tc_kind = t_off != 0xFF && b_off != 0xFF ? kTcShort2Frac : kTcShort2; break;
    case gvk::DECLTYPE_SHORT4: tc_kind = kTcShort4Tree; break;
    case gvk::DECLTYPE_FLOAT2: tc_kind = kTcFloat2; break;
    default: tc_off = 0xFF; break;
    }
    if (normal_kind == kNormalNone)
        normal_off = 0xFF;
    if (normal_off % 4 || (tc_off != 0xFF && tc_off % 4) || (t_off != 0xFF && t_off % 4) || (b_off != 0xFF && b_off % 4))
        return false;
    layout = geom->vb_stride | (normal_off << 8) | (tc_off << 16) | (tc_kind << 24) | (normal_kind << 28);
    layout2 = t_off | (b_off << 8);
    return true;
}

// The texture bound to s_base in pass 0 (the albedo the G-buffer samples); the first one otherwise.
ref_texture da_rt_albedo(ShaderElement* element)
{
    if (!element || element->passes.empty())
        return {};
    SPass* pass = element->passes[0]._get();
    if (!pass || !pass->T)
        return {};
    u32 stage = kNone;
    if (pass->constants)
    {
        if (const ref_constant c = pass->constants->get("s_base", RC_texture))
            stage = c->samp.index;
    }
    for (const auto& [slot, texture] : *pass->T)
    {
        if (slot == stage && texture)
            return texture;
    }
    for (const auto& [slot, texture] : *pass->T)
    {
        if (texture && !texture->isUser())
            return texture;
    }
    return {};
}

bool da_rt_alpha_tested(ShaderElement* element)
{
    if (!element || element->passes.empty() || !element->passes[0]->program->ps)
        return false;
    pcstr name = element->passes[0]->program->ps->cName.c_str();
    return name && strstr(name, "aref");
}

// The element that shades the G-buffer; null for what no ray may see (glass, water, decals,
// wallmarks, distortion).
ShaderElement* da_rt_scene_element(CRenderVisual* visual)
{
    Shader* shader = visual->shader._get();
    if (!shader)
        return nullptr;
    ShaderElement* e = shader->E[SE_R2_NORMAL_HQ]._get();
    if (!e)
        e = shader->E[SE_R2_NORMAL_LQ]._get();
    if (!e || e->passes.empty() || e->flags.iPriority / 2 != 0 || e->flags.bStrictB2F || e->flags.bWmark || e->flags.bDistort)
        return nullptr;
    return e;
}

bool da_rt_casts_sun_shadow(CRenderVisual* visual)
{
    Shader* shader = visual->shader._get();
    return shader && shader->E[SE_R2_SHADOW]._get();
}

// A mesh of the engine's buffers: the full-detail window of a progressive one.
bool da_rt_engine_mesh(Fvisual* v, ShaderElement* element, DaRtMesh& mesh)
{
    if (!v->rm_geom || !v->p_rm_Vertices || !v->p_rm_Indices)
        return false;
    if (!da_rt_layout(&*v->rm_geom, mesh.layout, mesh.layout2))
        return false;
    mesh.stride = v->rm_geom->vb_stride;
    mesh.vb = *v->p_rm_Vertices;
    mesh.ib = *v->p_rm_Indices;
    mesh.vb_serial = v->p_rm_Vertices->Serial();
    mesh.ib_serial = v->p_rm_Indices->Serial();
    mesh.vb_offset = v->vBase * mesh.stride;
    mesh.vertex_count = v->vCount;
    u32 first = v->iBase, count = v->dwPrimitives * 3;
    if (v->Type == MT_PROGRESSIVE)
    {
        if (const auto* pm = smart_cast<FProgressive*>(v))
        {
            const FSlideWindowItem& swi = DaRtProgressiveAccess::windows(*pm);
            if (swi.count && swi.sw)
            {
                first = v->iBase + swi.sw[0].offset;
                count = u32(swi.sw[0].num_tris) * 3;
            }
        }
    }
    mesh.ib_offset = first * 2;
    mesh.index_count = count;
    if (!mesh.vb || !mesh.ib || !mesh.vertex_count || count < 3)
        return false;
    mesh.albedo = da_rt_albedo(element);
    mesh.flags = (da_rt_alpha_tested(element) ? kGeomAlpha : 0u) | (element->flags.bEmissive ? kGeomEmissive : 0u);
    return true;
}

bool da_rt_tree_mesh(FTreeVisual* tree, ShaderElement* element, DaRtMesh& mesh)
{
    VisualDraw draw;
    if (!tree->window(0, draw) || !draw.geometry || !draw.geometry->vb || !draw.geometry->ib)
        return false;
    if (!da_rt_layout(draw.geometry, mesh.layout, mesh.layout2))
        return false;
    mesh.stride = draw.geometry->vb_stride;
    mesh.vb = draw.geometry->vb;
    mesh.ib = draw.geometry->ib;
    mesh.vb_serial = tree->p_rm_Vertices->Serial();
    mesh.ib_serial = tree->p_rm_Indices->Serial();
    mesh.vb_offset = draw.base_vertex * mesh.stride;
    mesh.vertex_count = draw.vertex_count;
    mesh.ib_offset = draw.start_index * 2;
    mesh.index_count = draw.primitive_count * 3;
    if (!mesh.vertex_count || mesh.index_count < 3)
        return false;
    mesh.albedo = da_rt_albedo(element);
    mesh.flags = (da_rt_alpha_tested(element) ? kGeomAlpha : 0u) | (element->flags.bEmissive ? kGeomEmissive : 0u);
    return true;
}

// A cut-out whose mask texture is unknown is left to the raster, shadow included: the rays would find
// no surface on it (rt_alpha_solid).
bool da_rt_mask_known(const DaRtMesh& mesh) { return !(mesh.flags & kGeomAlpha) || mesh.albedo; }

DaRtTriangles da_rt_triangles(DaRtAddress vb, u32 stride, u32 vertex_count, DaRtAddress ib, u32 index_count, bool alpha)
{
    DaRtTriangles t;
    t.vb = vb;
    t.stride = stride;
    t.vertex_count = vertex_count;
    t.ib = ib;
    t.index_count = index_count;
    t.alpha = alpha;
    return t;
}

void da_rt_instance(DaRtInstanceDesc& d, const Fmatrix& m, u32 id, u8 mask, u32 flags, DaRtAddress blas)
{
    d.transform[0][0] = m.i.x;
    d.transform[0][1] = m.j.x;
    d.transform[0][2] = m.k.x;
    d.transform[0][3] = m.c.x;
    d.transform[1][0] = m.i.y;
    d.transform[1][1] = m.j.y;
    d.transform[1][2] = m.k.y;
    d.transform[1][3] = m.c.y;
    d.transform[2][0] = m.i.z;
    d.transform[2][1] = m.j.z;
    d.transform[2][2] = m.k.z;
    d.transform[2][3] = m.c.z;
    d.id = id;
    d.mask = mask;
    d.contribution = 0;
    d.flags = flags;
    d.accel = blas;
}

// ---- the scene --------------------------------------------------------------------------------

struct DaRtStaticItem
{
    DaRtMesh mesh;
    u8 mask{};
    Fvector center{};
};

struct DaRtTreeItem
{
    DaRtMesh mesh;
    u8 mask{};
    Fmatrix world;
    DaRtInstanceRecord record{};
};

struct DaRtBlas
{
    DaRtAccel* as{}; // the structure traced (compacted once the sizes are back)
    DaRtAccel* uncompacted{};
    u64 result_size{}, scratch_size{};
    u32 first_record{};
    xr_vector<u32> meshes; // DaRtScene::meshes
    u8 mask{};
    bool tree{};
};

// A rigid moving mesh's structure, built once and instanced with the object's world.
struct DaRtDynBlas
{
    DaRtAccel* as{};
    DaRtGeometryRecord record{};
    u32 last_frame{};
    bool built{};
};

// One character part on the GPU: the refitted structure over its place among the frame's skinned vertices.
struct DaRtSkinned
{
    DaRtAccel* as{};
    u64 as_size{}, build_scratch{}, update_scratch{};
    u32 built_frame{};
    u32 last_frame{};
    bool built{};
    // What the structure was built from: a refit needs the same topology.
    u32 indices_serial{}; // IndexStagingBuffer::Serial
    u32 vertices{}, first{}, count{}, flags{};
    DaRtGeometryRecord record{};
};

// A bindless raw view of an engine buffer. Those the moving objects registered are referenced
// until evicted: their model may be freed meanwhile, and the address must not name another buffer.
struct DaRtBufferSlot
{
    u32 index{kNone};
    u32 last_frame{};
    bool held{};
};

// A moving object's texture: referenced until evicted, so the key cannot name a freed one.
struct DaRtDynTexture
{
    ref_texture texture;
    u32 index{kNone};
    gvk::ShaderResourceView* view{};
    u32 last_frame{};
};

// The voxel terrain in the scene: a structure a chunk, built in the frame the chunk is first drawn in and made compact
// once its size has come back.
struct DaRtTerrainChunk
{
    DaRtAccel* as{};
    u64 size{};
    u32 serial{}; // DaVoxelChunk::serial
    u32 last_frame{};
    u32 retry{}; // the frame to try again at after there was no memory
};
struct DaRtTerrain
{
    struct Batch
    {
        DaRtSizeQuery* sizes{};
        xr_vector<std::pair<u32, u32>> chunks; // the id and the serial
    };
    struct Slot
    {
        const void* of{};
        u32 index{kNone};
    };
    xr_node_hash_map<u32, DaRtTerrainChunk> chunks;
    xr_vector<Batch> batches; // built, their compacted sizes on the way
    Slot vertices, indices, palette, ids;
    u64 bytes{};
    bool logged{};
};

struct DaRtScene
{
    // A level is loaded: its visuals may be walked. Survives the release of everything below.
    bool level{};
    // Collected (CPU).
    bool collected{};
    xr_vector<DaRtStaticItem> statics;
    xr_vector<DaRtTreeItem> trees;

    // Built.
    bool ready{};
    bool refused{}; // over the memory budget (tried again later, g_rt_retry) or failed: effects stay off for this level
    xr_vector<DaRtMesh> meshes; // one geometry record each
    xr_vector<DaRtBlas> blases;
    xr_vector<DaRtInstanceDesc> instances; // static + multiple-use, CPU copy
    xr_vector<DaRtInstanceRecord> instance_records;
    xr_vector<u32> crowns;       // the instances of the plants' leaves
    xr_vector<float> crowns_day; // by species, the leaves they were last masked by (da_rt_shed_crowns)
    xr_vector<DaRtGeometryRecord> records;
    DaRtBuffer* geometry_table{};
    DaRtBuffer* instance_table{};
    DaRtAccel* tlas{};
    DaRtBuffer* tlas_scratch{};
    gvk::ShaderResourceView* tlas_view{};
    bool tlas_dynamic{}; // the top-level structure holds moving objects
    // What the top level was last built from: a frame that changes nothing builds nothing, one that only moves or refits
    // what it holds updates it in place (da_rt_build_tlas).
    xr_vector<DaRtInstanceDesc> tlas_last_dynamic;
    u32 tlas_last_total{};
    u32 tlas_last_flags{};
    u32 tlas_updates{}; // updates since the last full build
    bool tlas_valid{};
    bool tlas_blas_changed{}; // a structure the top level names was refitted this frame

    // Bindless: every static texture in one range (the records index it), every engine buffer its slot.
    xr_vector<ref_texture> textures;
    xr_vector<gvk::ShaderResourceView*> texture_views;
    u32 texture_base{kNone};
    xr_flat_hash_map<gvk::Buffer*, DaRtBufferSlot> buffers;
    // Those the device writes: every pass requires their read state.
    xr_vector<gvk::Resource*> written_buffers;
    u64 texture_generation{};

    // Moving objects.
    xr_node_hash_map<DaRtMeshKey, DaRtDynBlas, DaRtMeshKeyHash> dyn_blas;
    xr_node_hash_map<CRenderVisual*, DaRtSkinned> skinned;
    xr_flat_hash_map<CTexture*, DaRtDynTexture> dyn_textures;
    bool dyn_textures_added{}; // a texture joined this frame: its read state is required
    DaRtTerrain terrain;
    DaRtBuffer* dyn_scratch{};
    u64 dyn_scratch_size{};

    DaRtSceneBinding binding;
    u64 memory{}; // bytes of structures and tables, for the log
};
DaRtScene g_scene;

// A scene refused for the video memory it would take: the frame of the next try (0: none), the tries so far and the free
// memory the refused build needed. A restart of the renderer frees the old targets over the frames that follow it, a
// level's textures settle after its load, another program gives its memory back: what does not fit at once often fits
// seconds or minutes later. A try walks the level again (a hitch), so after the first two a try first asks the budget
// alone and walks the level only when the memory the last one needed is free.
struct DaRtRetry
{
    bool memory_short{}; // set by the build that refused
    u32 frame{};
    u32 tries{};
    u64 need{};
} g_rt_retry;
constexpr u32 kRetryFrames[2] = {120, 900};
constexpr u32 kRetryIdleFrames = 300;
constexpr u32 kRetryLogged = 3;
} // namespace

namespace
{
// The bindless slot of an engine buffer; kNone when the range is full (not remembered: a later frame
// may find room). `moving`: a moving object's buffer, referenced until da_rt_evict_dynamic lets it go. `written`: the
// device writes it while the scene stands.
u32 da_rt_buffer_slot(gvk::Buffer* buffer, bool moving = false, bool written = false)
{
    if (!buffer)
        return kNone;
    if (const auto it = g_scene.buffers.find(buffer); it != g_scene.buffers.end())
    {
        it->second.last_frame = Device.dwFrame;
        return it->second.index;
    }
    const u32 index = da_rt_bindless_alloc(1);
    if (index == da_rt_bindless_invalid)
        return kNone;
    da_rt_bindless_buffer(index, buffer);
    if (moving)
        buffer->AddRef();
    g_scene.buffers.emplace(buffer, DaRtBufferSlot{index, Device.dwFrame, moving});
    if (written)
        g_scene.written_buffers.push_back(buffer);
    return index;
}

void da_rt_free_bindless(u32& index, u32 count = 1)
{
    if (index != kNone)
        da_rt_bindless_free(index, count);
    index = kNone;
}

gvk::ShaderResourceView* da_rt_texture_view(CTexture* t)
{
    if (!t)
        return nullptr;
    // (The rays read it: the census counts it as drawn.)
    t->m_bound_frame.store(Device.dwFrame, std::memory_order_relaxed);
    t->stream_floor(g_rt_scene_limits->least_texture);
    return t->get_SRView();
}

// ---- collection ---------------------------------------------------------------------------------

void da_rt_collect_visual(CRenderVisual* visual, xr_flat_hash_set<CRenderVisual*>& visited)
{
    if (!visual || !visited.insert(visual).second)
        return;
    switch (visual->Type)
    {
    case MT_HIERRARHY:
    case MT_LOD: // the billboard facets are the FLOD itself; its children are the models
        for (CRenderVisual* child : static_cast<FHierrarhyVisual*>(visual)->children)
            da_rt_collect_visual(child, visited);
        return;
    case MT_NORMAL:
    case MT_PROGRESSIVE:
    {
        ShaderElement* element = da_rt_scene_element(visual);
        auto* mesh_visual = smart_cast<Fvisual*>(visual);
        if (!element || !mesh_visual)
            return;
        DaRtStaticItem item;
        if (!da_rt_engine_mesh(mesh_visual, element, item.mesh) || !da_rt_mask_known(item.mesh))
            return;
        if (!da_rt_casts_sun_shadow(visual))
            item.mask = kMaskNoShadow;
        else
        {
            item.mask = item.mesh.flags & kGeomAlpha ? kMaskStaticAlpha : kMaskStatic;
            // Its sun shadow comes from the rays: the near and middle cascades skip it.
            visual->rt_static = true;
        }
        item.center = visual->vis.sphere.P;
        g_scene.statics.push_back(std::move(item));
        return;
    }
    case MT_TREE_ST:
    case MT_TREE_PM:
    {
        auto* tree = static_cast<FTreeVisual*>(visual);
        ShaderElement* element = da_rt_scene_element(visual);
        if (!element)
            return;
        DaRtTreeItem item;
        const FTreeVisualColors colors = tree->colors();
        item.world = tree->world();
        item.record = {item.world.c.y, colors.scale.w, colors.bias.w, kInstTree};
        if (!da_rt_tree_mesh(tree, element, item.mesh) || !da_rt_mask_known(item.mesh))
            return;
        if (tree->rigid())
        {
            // Stumps, logs, props: the wind never moves them, so they are the static world.
            if (!da_rt_casts_sun_shadow(visual))
                item.mask = kMaskNoShadow;
            else
            {
                item.mask = item.mesh.flags & kGeomAlpha ? kMaskStaticAlpha : kMaskStatic;
                visual->rt_static = true;
            }
        }
        else if (item.mesh.flags & kGeomAlpha)
            item.mask = kMaskFoliage; // crowns sway: reflections only, their shadows stay in the cascades
        else
        {
            item.mask = kMaskTrunk;
            item.record.flags |= kInstTrunk;
        }
        g_scene.trees.push_back(std::move(item));
        return;
    }
    default: return; // particles, fluid volumes, skeletons (none in the level geometry)
    }
}

// The trees and the bushes as they are drawn (da_veg_rays): a crown is foliage, which the occlusion and shadow rays skip as
// they skip every swaying crown, and so is a bush's wood; a tree's is a trunk.
void da_rt_collect_plants()
{
    DaVegRays veg;
    if (!da_veg_rays(veg))
        return;
    const auto mesh_of = [&veg](const DaVegRays::Run& run, bool crown, u32 leaf0) {
        DaRtMesh m;
        m.vb = crown ? veg.foliage : veg.wood;
        m.stride = crown ? 32 : 36;
        m.vb_offset = run.vertex * m.stride;
        m.vertex_count = run.vertices;
        m.ib = veg.indices;
        m.ib_offset = run.index * u32(sizeof(u32));
        m.index_count = run.indices;
        m.layout = m.stride | ((crown ? kNormalLeaf : kNormalWood) << 28);
        m.flags = kGeomIndex32 | (crown ? kGeomAlpha : 0u);
        if (crown)
        {
            m.leaves = veg.leaves;
            m.leaf0 = leaf0;
        }
        return m;
    };
    g_scene.trees.reserve(g_scene.trees.size() + veg.plants.size() * 2);
    for (const DaVegRays::Plant& P : veg.plants)
    {
        const DaVegRays::Model& M = veg.models[P.model];
        const u32 flags = kInstTree | kInstPlant | (P.red ? kInstRed : 0u) | (P.dead ? kInstDead : 0u) | ((P.species + 1) << 8) |
            (u32(u8(P.pheno)) << 16) | (u32(P.lead >> 4) << 24) | (u32(std::clamp(P.youth, 0.f, 1.f) * 15.f + 0.5f) << 28);
        for (const bool crown : {false, true})
        {
            const DaVegRays::Run& run = crown ? M.crown : M.wood;
            if (run.indices < 3 || (crown && P.dead))
                continue;
            DaRtTreeItem& item = g_scene.trees.emplace_back();
            item.mesh = mesh_of(run, crown, M.leaf0);
            item.mask = crown || P.bush ? kMaskFoliage : kMaskTrunk;
            item.world = P.world;
            item.record = {P.foot, P.hemi, 0.f, flags | (item.mask == kMaskTrunk ? kInstTrunk : 0u)};
        }
    }
}

// The reed beds as the blades grow them (da_reeds_rays): foliage, as the crowns are.
void da_rt_collect_reeds()
{
    DaReedRays reeds;
    if (!da_reeds_rays(reeds))
        return;
    constexpr u32 stride = 20;
    g_scene.trees.reserve(g_scene.trees.size() + reeds.clumps.size());
    for (const DaReedRays::Clump& c : reeds.clumps)
    {
        const DaReedRays::Model& M = reeds.models[c.model];
        if (!M.indices)
            continue;
        DaRtTreeItem& item = g_scene.trees.emplace_back();
        item.mesh.vb = reeds.vertices;
        item.mesh.stride = stride;
        item.mesh.vb_offset = M.vertex * stride;
        item.mesh.vertex_count = M.vertices;
        item.mesh.ib = reeds.indices;
        item.mesh.ib_offset = M.index * u32(sizeof(u32));
        item.mesh.index_count = M.indices;
        item.mesh.layout = stride | (u32(kNormalReed) << 28);
        item.mesh.flags = kGeomIndex32;
        item.mesh.leaves = reeds.tables;
        item.mask = kMaskFoliage;
        item.world = c.world;
        item.record = {c.foot, c.sky, 0.f, 0u};
    }
}

// An effect switched on whose passes and targets exist (an RT row restarts the renderer, which makes
// both; a console toggle without the restart has nothing to draw into).
bool da_rt_wanted()
{
    const auto wanted = [](RtEffect effect, int setting) {
        return setting && da_rt_pass_ready(effect) && da_rt_targets_ready(effect);
    };
    return wanted(RtEffect::Reflections, ps_r__rt_reflections) || wanted(RtEffect::Shadows, ps_r__rt_shadows) ||
        wanted(RtEffect::AO, ps_r__rtao) || wanted(RtEffect::GI, ps_r__rt_gi);
}

void da_rt_collect()
{
    CTimer timer;
    timer.Start();
    auto& dsgraph = RImplementation.get_imm_context();
    xr_flat_hash_set<CRenderVisual*> visited;
    for (IRender_Sector* s : dsgraph.Sectors)
    {
        auto* sector = static_cast<CSector*>(s);
        if (!sector)
            continue;
        da_rt_collect_visual(sector->root(), visited);
    }
    da_rt_collect_plants();
    da_rt_collect_reeds();
    g_scene.collected = true;
    if (g_rt_retry.tries < kRetryLogged)
        Msg("* [rt] level: %u static meshes, %u multiple-use models collected (%.1f ms)", u32(g_scene.statics.size()),
        u32(g_scene.trees.size()), timer.GetElapsed_sec() * 1000.f);
}
} // namespace

void da_rt_level_load()
{
    da_rt_scene_release();
    g_rt_retry = {};
    g_scene = {};
    g_scene.level = true;
    // An effect on at load walks the level inside the loading time.
    if (da_rt_available() && da_rt_wanted())
        da_rt_collect();
}

void da_rt_level_unload()
{
    da_rt_scene_release();
    g_rt_retry = {};
    // The level's visuals go with it: nothing collected may outlive them.
    g_scene = {};
}

bool da_rt_scene_ready()
{
    return g_scene.ready;
}

const DaRtSceneBinding& da_rt_scene_binding() { return g_scene.binding; }

void da_rt_require_geometry(DaRtSection& section)
{
    if (!g_scene.written_buffers.empty())
        section.require_read(g_scene.written_buffers.data(), u32(g_scene.written_buffers.size()));
}

namespace
{
// ---- the static build ------------------------------------------------------------------------------

constexpr u32 kStaticBlasFlags = DaRtBuildFastTrace | DaRtBuildCompaction;

bool da_rt_blas_inputs(const DaRtBlas& blas, xr_vector<DaRtTriangles>& out)
{
    out.clear();
    out.reserve(blas.meshes.size());
    for (const u32 m : blas.meshes)
    {
        const DaRtMesh& mesh = g_scene.meshes[m];
        const DaRtAddress vb = da_rt_engine_address(mesh.vb);
        const DaRtAddress ib = da_rt_engine_address(mesh.ib);
        if (!vb || !ib)
            return false;
        out.push_back(da_rt_triangles(vb + mesh.vb_offset, mesh.stride, mesh.vertex_count, ib + mesh.ib_offset, mesh.index_count,
            mesh.flags & kGeomAlpha));
        out.back().index32 = mesh.flags & kGeomIndex32;
    }
    return true;
}

DaRtGeometryRecord da_rt_record(const DaRtMesh& mesh, u32 texture_index, u32 extra_flags)
{
    DaRtGeometryRecord r{};
    r.vb = da_rt_buffer_slot(mesh.vb);
    r.vb_offset = mesh.vb_offset;
    r.ib = da_rt_buffer_slot(mesh.ib);
    r.ib_offset = mesh.ib_offset;
    r.layout = mesh.layout;
    r.layout2 = mesh.layout2;
    r.albedo = texture_index;
    r.flags = mesh.flags | extra_flags;
    if (mesh.leaves)
    {
        r.layout2 = da_rt_buffer_slot(mesh.leaves, false, (mesh.layout >> 28) == kNormalReed);
        r.albedo = mesh.leaf0;
        if (r.layout2 == kNone)
            r.vb = kNone;
    }
    return r;
}

// Every static texture the records name, in one bindless range; the requirement of the read state.
bool da_rt_write_textures()
{
    const u32 count = u32(g_scene.textures.size());
    g_scene.texture_views.assign(count, nullptr);
    if (!count)
    {
        g_scene.texture_base = kNone;
        return true;
    }
    const u32 base = da_rt_bindless_alloc(count);
    if (base == da_rt_bindless_invalid)
        return false;
    for (u32 i = 0; i < count; ++i)
    {
        g_scene.texture_views[i] = da_rt_texture_view(g_scene.textures[i]._get());
        da_rt_bindless_texture(base + i, g_scene.texture_views[i]);
    }
    // The previous range is read by frames still in flight: freed after this frame's fence.
    da_rt_free_bindless(g_scene.texture_base, count);
    g_scene.texture_base = base;
    return true;
}

void da_rt_require_textures(DaRtSection& section)
{
    xr_vector<gvk::Resource*> resources;
    resources.reserve(g_scene.textures.size() + g_scene.dyn_textures.size());
    const auto add = [&](gvk::ShaderResourceView* view) {
        if (!view)
            return;
        gvk::Resource* resource = nullptr;
        view->GetResource(&resource);
        if (resource)
        {
            resources.push_back(resource);
            resource->Release(); // the view keeps it alive
        }
    };
    for (gvk::ShaderResourceView* view : g_scene.texture_views)
        add(view);
    for (const auto& [texture, slot] : g_scene.dyn_textures)
        add(slot.view);
    if (!resources.empty())
        section.require_read(resources.data(), u32(resources.size()));
}

bool da_rt_create_tlas(u32 capacity)
{
    u64 result = 0, scratch = 0;
    for (const u32 flags : {u32(DaRtBuildFastTrace), u32(DaRtBuildFastBuild)})
    {
        DaRtSizes sizes;
        if (!da_rt_sizes(nullptr, capacity, flags | DaRtBuildAllowUpdate, sizes))
            return false;
        result = std::max(result, sizes.result);
        scratch = std::max({scratch, sizes.build, sizes.update});
    }
    g_scene.tlas_valid = false;
    if (!result || !(g_scene.tlas = da_rt_accel_create(da_align(result, kAsAlign), true, "rt tlas")) ||
        !(g_scene.tlas_scratch = da_rt_buffer_create(da_align(std::max<u64>(scratch, 256), kAsAlign), "rt tlas scratch")) ||
        !(g_scene.tlas_view = da_rt_accel_view(g_scene.tlas)))
        return false;
    g_scene.memory += result + scratch;
    return true;
}

// A crown without a leaf today is not there for any ray: the rays which take a crown for a whole - the sky's light under it -
// would find the summer's shade under a bare bush, the others would test every fallen leaf.
void da_rt_shed_crowns()
{
    if (g_scene.crowns.empty())
        return;
    xr_vector<float> day(da_veg::kSpecies);
    for (u32 s = 0; s < day.size(); ++s)
        day[s] = da_veg_leaves(s, 0.f, 0.f) + 2.f * da_veg_leaves(s, 1.f, 1.f);
    if (day == g_scene.crowns_day)
        return;
    g_scene.crowns_day = std::move(day);
    const float bare = g_rt_scene_limits->bare_crown;
    for (const u32 i : g_scene.crowns)
    {
        const u32 flags = g_scene.instance_records[i].flags;
        const bool leafy = (flags & kInstRed) ||
            da_veg_leaves(((flags >> 8) & 0xFF) - 1, float((flags >> 24) & 0xF) / 15.f, float(flags >> 28) / 15.f) > bare;
        const u32 mask = leafy ? kMaskFoliage : 0;
        if (g_scene.instances[i].mask == mask)
            continue;
        g_scene.instances[i].mask = mask;
        g_scene.tlas_valid = false;
    }
}

// Records the top-level build over the static instances and `dynamic` more (moving objects).
bool da_rt_build_tlas(DaRtSection& section, const DaRtInstanceDesc* dynamic, u32 dynamic_count, bool fast_build)
{
    const u32 total = u32(g_scene.instances.size()) + dynamic_count;
    const u32 flags = (fast_build ? DaRtBuildFastBuild : DaRtBuildFastTrace) | DaRtBuildAllowUpdate;
    const bool blas_changed = std::exchange(g_scene.tlas_blas_changed, false);
    // The static instances change only with the scene (which makes the structure anew): the moving ones decide. The same
    // records and no refit: the structure is this frame's already. The same structures, masks, flags and ids with other
    // transforms, or a refit: an update, at most scene_updates in a row.
    bool update = false;
    if (g_scene.tlas_valid && g_scene.binding.tlas && total == g_scene.tlas_last_total && flags == g_scene.tlas_last_flags &&
        dynamic_count == g_scene.tlas_last_dynamic.size())
    {
        const DaRtInstanceDesc* last = g_scene.tlas_last_dynamic.data();
        if (!blas_changed && (!dynamic_count || !std::memcmp(dynamic, last, dynamic_count * sizeof(DaRtInstanceDesc))))
            return true;
        update = g_scene.tlas_updates < g_rt_scene_limits->scene_updates;
        for (u32 i = 0; update && i < dynamic_count; ++i)
        {
            const DaRtInstanceDesc& a = dynamic[i];
            const DaRtInstanceDesc& b = last[i];
            update = a.accel == b.accel && a.id == b.id && a.mask == b.mask && a.contribution == b.contribution && a.flags == b.flags;
        }
    }
    const u64 bytes = u64(std::max(total, 1u)) * sizeof(DaRtInstanceDesc);
    // Instance records start at 16 bytes (gvk::RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT, Vulkan the same).
    const DaRtUpload span = section.upload(bytes, 16);
    if (!span.cpu)
    {
        // The structure keeps its last build, whose moving objects name tables that are gone: the
        // passes trace the empty scene until a build succeeds.
        if (g_scene.tlas_dynamic)
            g_scene.binding.tlas = nullptr;
        return false;
    }
    auto* out = static_cast<DaRtInstanceDesc*>(span.cpu);
    if (!g_scene.instances.empty())
        std::memcpy(out, g_scene.instances.data(), g_scene.instances.size() * sizeof(DaRtInstanceDesc));
    if (dynamic_count)
        std::memcpy(out + g_scene.instances.size(), dynamic, dynamic_count * sizeof(DaRtInstanceDesc));

    DaRtBuild build;
    build.dst = g_scene.tlas;
    build.src = g_scene.tlas;
    build.count = total;
    build.instances = span.address;
    build.flags = flags;
    build.update = update;
    build.scratch = da_rt_address(g_scene.tlas_scratch);
    // The previous build's readers and this build's scratch.
    section.barrier();
    section.build(build);
    section.barrier();
    g_scene.tlas_dynamic = dynamic_count != 0;
    g_scene.binding.tlas = g_scene.tlas_view;
    g_scene.tlas_valid = true;
    g_scene.tlas_last_total = total;
    g_scene.tlas_last_flags = flags;
    g_scene.tlas_updates = update ? g_scene.tlas_updates + 1 : 0;
    g_scene.tlas_last_dynamic.assign(dynamic, dynamic + dynamic_count);
    return true;
}

bool da_rt_scene_build()
{
    CTimer timer;
    timer.Start();

    // 1. Structures: static meshes by cell and class, multiple-use models by their geometry.
    g_scene.meshes.clear();
    g_scene.blases.clear();
    xr_flat_hash_map<u64, u32> cells;
    const float cell_size = g_rt_scene_limits->cell_size;
    for (const DaRtStaticItem& item : g_scene.statics)
    {
        const s64 cx = s64(std::floor(item.center.x / cell_size)) + 32768;
        const s64 cz = s64(std::floor(item.center.z / cell_size)) + 32768;
        const u64 key = (u64(item.mask) << 40) | (u64(cx & 0xFFFFF) << 20) | u64(cz & 0xFFFFF);
        auto [it, fresh] = cells.emplace(key, u32(g_scene.blases.size()));
        if (fresh)
        {
            DaRtBlas& blas = g_scene.blases.emplace_back();
            blas.mask = item.mask;
        }
        g_scene.blases[it->second].meshes.push_back(u32(g_scene.meshes.size()));
        g_scene.meshes.push_back(item.mesh);
    }
    xr_flat_hash_map<DaRtMeshKey, u32, DaRtMeshKeyHash> models;
    xr_vector<u32> tree_blas(g_scene.trees.size());
    for (u32 i = 0; i < g_scene.trees.size(); ++i)
    {
        const DaRtTreeItem& item = g_scene.trees[i];
        auto [it, fresh] = models.emplace(da_rt_key(item.mesh), u32(g_scene.blases.size()));
        if (fresh)
        {
            DaRtBlas& blas = g_scene.blases.emplace_back();
            blas.tree = true;
            blas.meshes.push_back(u32(g_scene.meshes.size()));
            g_scene.meshes.push_back(item.mesh);
        }
        tree_blas[i] = it->second;
    }
    if (g_scene.blases.empty() && !da_voxel_active())
    {
        Msg("~ [rt] scene: the level has no geometry the rays can use");
        return false;
    }

    // 2. Sizes, and the memory budget: crowns and trunks go first, then the scene.
    xr_vector<DaRtTriangles> inputs;
    u64 result_total = 0, scratch_max = 0, foliage_total = 0;
    for (DaRtBlas& blas : g_scene.blases)
    {
        DaRtSizes sizes;
        if (!da_rt_blas_inputs(blas, inputs) || !da_rt_sizes(inputs.data(), u32(inputs.size()), kStaticBlasFlags, sizes))
        {
            Msg("! [rt] scene: a level buffer has no native range");
            return false;
        }
        blas.result_size = da_align(sizes.result, kAsAlign);
        blas.scratch_size = da_align(sizes.build, kAsAlign);
        result_total += blas.result_size;
        scratch_max = std::max(scratch_max, blas.scratch_size);
    }
    // What leaving the trees out saves: each structure once, and only one no other instance names
    // (bit 0: a crown or trunk uses it, bit 1: something else does).
    xr_vector<u8> tree_use(g_scene.blases.size(), 0);
    for (u32 i = 0; i < g_scene.trees.size(); ++i)
        tree_use[tree_blas[i]] |= (g_scene.trees[i].mask & (kMaskFoliage | kMaskTrunk)) ? 1 : 2;
    for (u32 b = 0; b < g_scene.blases.size(); ++b)
    {
        if (tree_use[b] == 1)
            foliage_total += g_scene.blases[b].result_size;
    }
    const u64 scratch_size = std::max(kScratchBatch, scratch_max);
    const u64 tables = (g_scene.meshes.size() * sizeof(DaRtGeometryRecord)) +
        (g_scene.statics.size() + g_scene.trees.size()) * sizeof(DaRtInstanceRecord);
    const u64 estimate = result_total + scratch_size + tables;
    bool drop_foliage = false;
    u64 budget = 0, usage = 0;
    if (da_rt_video_memory(budget, usage) && budget)
    {
        const u64 free = budget > usage ? budget - usage : 0;
        const u64 reserve = g_rt_scene_limits->reserve();
        if (free < estimate + reserve)
        {
            const u64 kept = estimate > foliage_total ? estimate - foliage_total : 0;
            drop_foliage = free >= kept + reserve;
            if (!drop_foliage)
            {
                if (g_rt_retry.tries < kRetryLogged)
                    Msg("! [rt] scene refused: %.0f MB would leave less than %.0f MB of the %.0f MB video memory budget free "
                        "(%.0f MB in use)",
                        estimate / 1048576.0, reserve / 1048576.0, budget / 1048576.0, usage / 1048576.0);
                g_rt_retry.memory_short = true;
                g_rt_retry.need = kept + reserve;
                return false;
            }
            Msg("~ [rt] scene: trees left out of the reflections to stay within the video memory budget");
        }
    }

    // 3. Bindless slots, records and instances.
    xr_flat_hash_map<CTexture*, u32> texture_index;
    const auto texture_of = [&](const ref_texture& t) -> u32 {
        CTexture* texture = t._get();
        if (!texture)
            return kNone;
        auto [it, fresh] = texture_index.emplace(texture, u32(g_scene.textures.size()));
        if (fresh)
            g_scene.textures.push_back(t);
        return it->second;
    };
    g_scene.records.clear();
    for (DaRtBlas& blas : g_scene.blases)
    {
        blas.first_record = u32(g_scene.records.size());
        for (const u32 m : blas.meshes)
        {
            const DaRtMesh& mesh = g_scene.meshes[m];
            g_scene.records.push_back(da_rt_record(mesh, texture_of(mesh.albedo), 0));
        }
    }
    for (const DaRtGeometryRecord& r : g_scene.records)
    {
        if (r.vb == kNone || r.ib == kNone)
        {
            Msg("! [rt] scene: the bindless range is full");
            return false;
        }
    }
    if (!da_rt_write_textures())
    {
        Msg("! [rt] scene: no bindless range for %u textures", u32(g_scene.textures.size()));
        return false;
    }
    g_scene.texture_generation = da_rt_texture_generation();

    g_scene.instances.clear();
    g_scene.instance_records.clear();
    g_scene.crowns.clear();
    g_scene.crowns_day.clear();
    xr_vector<u32> instance_blas; // the structure each instance points at, once it exists
    constexpr u32 cull_none = da_rt_instance_cull_disable;
    for (u32 b = 0; b < g_scene.blases.size(); ++b)
    {
        const DaRtBlas& blas = g_scene.blases[b];
        if (blas.tree)
            continue;
        DaRtInstanceDesc& d = g_scene.instances.emplace_back();
        da_rt_instance(d, Fidentity, blas.first_record, blas.mask, cull_none, 0);
        g_scene.instance_records.push_back({0.f, 1.f, 0.f, 0u});
        instance_blas.push_back(b);
    }
    for (u32 i = 0; i < g_scene.trees.size(); ++i)
    {
        const DaRtTreeItem& item = g_scene.trees[i];
        if (drop_foliage && (item.mask & (kMaskFoliage | kMaskTrunk)))
            continue;
        const DaRtBlas& blas = g_scene.blases[tree_blas[i]];
        DaRtInstanceDesc& d = g_scene.instances.emplace_back();
        // A trunk reaches the occlusion rays' candidate loop, which accepts it near the root only.
        da_rt_instance(d, item.world, blas.first_record, item.mask,
            cull_none | (item.record.flags & kInstTrunk ? da_rt_instance_force_non_opaque : 0u), 0);
        if (item.mask == kMaskFoliage && (item.record.flags & kInstPlant) && (item.mesh.flags & kGeomAlpha))
            g_scene.crowns.push_back(u32(g_scene.instances.size()) - 1);
        g_scene.instance_records.push_back(item.record);
        instance_blas.push_back(tree_blas[i]);
    }
    // Only the structures an instance names are built (the budget may have left trees out).
    xr_vector<u8> used(g_scene.blases.size(), 0);
    for (const u32 b : instance_blas)
        used[b] = 1;

    // (A level whose ground is the voxel terrain alone: the tables keep one empty record.)
    if (g_scene.records.empty())
        g_scene.records.emplace_back();
    if (g_scene.instance_records.empty())
        g_scene.instance_records.emplace_back();

    // 4. Resources: the structures as built, one scratch, the compacted sizes' way back.
    const u32 count = u32(g_scene.blases.size());
    DaRtBuffer* scratch = nullptr;
    DaRtSizeQuery* sizes = nullptr;
    const auto cleanup = [&] {
        da_rt_release(scratch);
        da_rt_release(sizes);
    };
    scratch = da_rt_buffer_create(scratch_size, "rt build scratch");
    sizes = da_rt_size_query(std::max(count, 1u));
    bool created = scratch && sizes;
    for (u32 i = 0; created && i < count; ++i)
    {
        if (used[i])
            created = (g_scene.blases[i].uncompacted = da_rt_accel_create(g_scene.blases[i].result_size, false, "rt blas")) != nullptr;
    }
    created = created &&
        da_rt_create_tlas(u32(g_scene.instances.size()) + kMaxDynamicInstances + (da_voxel_active() ? kMaxTerrainInstances : 0u));
    if (!created)
    {
        cleanup();
        Msg("! [rt] scene: the acceleration structure memory could not be allocated");
        return false;
    }

    // 5. The tables and every bottom-level build, the sizes copied back.
    {
        CGpuTimerScope gpu(CGpuTimers::RtScene);
        DaRtSection section;
        if (!section)
        {
            cleanup();
            return false;
        }
        g_scene.geometry_table = section.upload_buffer(g_scene.records.data(),
            g_scene.records.size() * sizeof(DaRtGeometryRecord), "rt geometry table");
        g_scene.instance_table = section.upload_buffer(g_scene.instance_records.data(),
            g_scene.instance_records.size() * sizeof(DaRtInstanceRecord), "rt instance table");
        da_rt_require_textures(section);
        da_rt_require_geometry(section);

        u64 offset = 0;
        for (u32 i = 0; i < count; ++i)
        {
            DaRtBlas& blas = g_scene.blases[i];
            if (!used[i])
                continue;
            if (offset + blas.scratch_size > scratch_size)
            {
                // The next batch reuses the scratch.
                section.barrier();
                offset = 0;
            }
            da_rt_blas_inputs(blas, inputs);
            DaRtBuild build;
            build.dst = blas.uncompacted;
            build.geometry = inputs.data();
            build.count = u32(inputs.size());
            build.flags = kStaticBlasFlags;
            build.scratch = da_rt_address(scratch) + offset;
            build.sizes = sizes;
            build.size_index = i;
            section.build(build);
            offset += blas.scratch_size;
        }
        section.barrier();
        section.copy_sizes(sizes, count);
    }
    if (!g_scene.geometry_table || !g_scene.instance_table)
    {
        cleanup();
        Msg("! [rt] scene: the tables could not be uploaded");
        return false;
    }
    CTimer wait;
    wait.Start();
    da_rt_flush_wait();
    const float wait_ms = wait.GetElapsed_sec() * 1000.f;

    // 6. Compaction into exact-size buffers, then the top-level structure.
    u64 before = 0, after = 0;
    bool tlas_built = false;
    {
        xr_vector<u64> compacted(count, 0);
        if (!da_rt_read_sizes(sizes, compacted.data(), count))
            std::fill(compacted.begin(), compacted.end(), 0ull);
        CGpuTimerScope gpu(CGpuTimers::RtScene);
        DaRtSection section;
        if (!section)
        {
            cleanup();
            return false;
        }
        for (u32 i = 0; i < count; ++i)
        {
            DaRtBlas& blas = g_scene.blases[i];
            if (!used[i])
                continue;
            before += blas.result_size;
            const u64 size = da_align(compacted[i], kAsAlign);
            DaRtAccel* target = nullptr;
            if (compacted[i] && size < blas.result_size && (target = da_rt_accel_create(size, false, "rt blas compacted")))
            {
                section.compact(target, blas.uncompacted);
                blas.as = target;
                da_rt_release(blas.uncompacted);
                after += size;
            }
            else
            {
                blas.as = blas.uncompacted;
                blas.uncompacted = nullptr;
                after += blas.result_size;
            }
        }
        section.barrier();
        for (u32 i = 0; i < g_scene.instances.size(); ++i)
            g_scene.instances[i].accel = da_rt_address(g_scene.blases[instance_blas[i]].as);
        // The static instances name the compacted structures now: a full build.
        g_scene.tlas_valid = false;
        tlas_built = da_rt_build_tlas(section, nullptr, 0, false);
    }
    cleanup();
    if (!tlas_built)
    {
        Msg("! [rt] scene: the top-level structure could not be built");
        return false;
    }

    g_scene.memory += after + tables;
    g_scene.binding.tlas = g_scene.tlas_view;
    g_scene.binding.tables[0] = da_rt_address(g_scene.geometry_table);
    g_scene.binding.tables[1] = da_rt_address(g_scene.instance_table);
    g_scene.binding.tables[2] = 0;
    g_scene.binding.tables[3] = 0;
    g_scene.binding.static_instances = u32(g_scene.instances.size());
    g_scene.binding.static_texture_base = g_scene.texture_base;
    // The vegetation's species and season tables, read by the plants' hits (rt_geometry.hlsli rt_veg_*): the day's
    // copy writes them.
    {
        gvk::Buffer* veg = nullptr;
        u32 prof = 0, seas_first = 0, seas = 0;
        float snow = 0.f;
        const bool on = da_veg_rt_tables(veg, prof, seas_first, seas, snow);
        g_scene.binding.veg_tables = on ? da_rt_buffer_slot(veg, false, true) : kNone;
        g_scene.binding.veg_prof = prof;
        g_scene.binding.veg_seas = seas_first;
        g_scene.binding.veg_rows = seas;
    }
    u64 triangles = 0;
    for (const DaRtMesh& m : g_scene.meshes)
        triangles += m.index_count / 3;
    u64 vram_budget = 0, vram_usage = 0;
    da_rt_video_memory(vram_budget, vram_usage);
    Msg("* [rt] scene: %u BLAS, %llu tris, %.1f MB compacted (%.1f before), TLAS %u instances, %u textures, "
        "%.1f ms GPU wait, %.1f ms total; video memory %.0f of %.0f MB in use",
        count, triangles, after / 1048576.0, before / 1048576.0, u32(g_scene.instances.size()), u32(g_scene.textures.size()),
        wait_ms, timer.GetElapsed_sec() * 1000.f, vram_usage / 1048576.0, vram_budget / 1048576.0);
    return true;
}

// The scene's textures whose views changed (a reload, a recreation) move to fresh slots holding the new
// views; the old slots go back after the frames in flight are done with them.
void da_rt_repoint_textures()
{
    bool changed = false;
    for (u32 i = 0; i < g_scene.textures.size() && !changed; ++i)
        changed = da_rt_texture_view(g_scene.textures[i]._get()) != g_scene.texture_views[i];
    if (changed && da_rt_write_textures())
        g_scene.binding.static_texture_base = g_scene.texture_base;
    for (auto& [texture, slot] : g_scene.dyn_textures)
    {
        gvk::ShaderResourceView* view = da_rt_texture_view(texture);
        if (view == slot.view)
            continue;
        const u32 index = da_rt_bindless_alloc(1);
        if (index == da_rt_bindless_invalid)
            continue;
        da_rt_bindless_texture(index, view);
        da_rt_free_bindless(slot.index);
        slot.index = index;
        slot.view = view;
    }
}

// A texture reloaded, recreated or written in place: new views into a fresh range, and the read state.
void da_rt_refresh_textures(DaRtSection& section)
{
    const u64 generation = da_rt_texture_generation();
    if (generation == g_scene.texture_generation)
        return;
    g_scene.texture_generation = generation;
    da_rt_repoint_textures();
    da_rt_require_textures(section);
}

// ---- moving objects -----------------------------------------------------------------------------

struct DaRtFrameDynamic
{
    xr_vector<DaRtInstanceDesc> instances;
    xr_vector<DaRtInstanceRecord> instance_records;
    xr_vector<DaRtGeometryRecord> records;
};

struct DaRtSkinCandidate
{
    CSkeletonX* part;
    Fvisual* mesh;
    Fmatrix world;
    float hemi;
    u32 root; // DaRtSelection::roots
    bool casts; // has a shadow element: the cascades drew its shadow
};

struct DaRtRigidCandidate
{
    DaRtMesh mesh;
    Fmatrix world;
    float hemi;
    u32 root;
    bool casts;
};

// The moving objects the rays take this frame, chosen on the main thread before the sun cascades are drawn
// (da_rt_frame_collect): every renderable within reach by distance, characters to their cap, then the player's
// first-person shadow model and what it carries. `skip` is what the near and middle cascades leave to the rays:
// chosen now and traced whole by the last top level, so an object whose structure is still being built keeps its
// shadow map for that frame instead of losing its shadow.
struct DaRtSelection
{
    struct Root
    {
        IRenderable* renderable; // null: one of the player's casters
        IRenderVisual* visual;
        Fmatrix xform;
        float hemi;
    };
    xr_vector<Root> roots;
    u32 actor_first{}; // roots from here on are the player's
    xr_vector<IRenderable*> skip; // sorted
    // The visuals of the skipped objects the last top level traced (sorted): the cascades' task reads this frame's copy,
    // the structures' update rewrites the source while that task runs.
    xr_vector<IRenderVisual*> skip_visuals;
    bool actor_skip{};
    bool shadows{}; // the sun's rays take the moving objects this frame
};
DaRtSelection g_rt_sel;
// Traced whole by the last top level that held moving objects (sorted), the visuals they were traced with - their own and
// what they carry (sorted) - and the player's casters.
xr_vector<IRenderable*> g_rt_traced_last;
xr_vector<IRenderVisual*> g_rt_traced_visuals_last;
bool g_rt_actor_traced_last{};

u32 da_rt_dynamic_texture(const ref_texture& t)
{
    CTexture* texture = t._get();
    if (!texture)
        return kNone;
    if (const auto it = g_scene.dyn_textures.find(texture); it != g_scene.dyn_textures.end())
    {
        it->second.last_frame = Device.dwFrame;
        return it->second.index;
    }
    gvk::ShaderResourceView* view = da_rt_texture_view(texture);
    const u32 index = da_rt_bindless_alloc(1);
    if (index == da_rt_bindless_invalid)
        return kNone;
    da_rt_bindless_texture(index, view);
    g_scene.dyn_textures.emplace(texture, DaRtDynTexture{t, index, view, Device.dwFrame});
    g_scene.dyn_textures_added = true;
    return index;
}

// The index window of a model part: all of them, or its slide window.
bool da_rt_part_window(Fvisual* v, u32& first, u32& count)
{
    first = v->iBase;
    count = v->dwPrimitives * 3;
    if (auto* pm = smart_cast<FProgressive*>(v))
    {
        const FSlideWindowItem& swi = DaRtProgressiveAccess::windows(*pm);
        if (swi.count && swi.sw)
        {
            first += swi.sw[0].offset;
            count = u32(swi.sw[0].num_tris) * 3;
        }
    }
    return count >= 3 && v->p_rm_Indices;
}

bool da_rt_dyn_scratch(u64 size)
{
    if (size <= g_scene.dyn_scratch_size)
        return true;
    da_rt_release(g_scene.dyn_scratch);
    g_scene.dyn_scratch_size = 0;
    const u64 grown = da_align(std::max<u64>(size, 8ull << 20), kAsAlign);
    if (!(g_scene.dyn_scratch = da_rt_buffer_create(grown, "rt dynamic scratch")))
        return false;
    g_scene.dyn_scratch_size = grown;
    return true;
}

// Builds one rigid structure over a scratch region; false when the frame's scratch is used up.
bool da_rt_build_rigid(DaRtSection& section, DaRtDynBlas& entry, const DaRtTriangles& geometry, u64& scratch_used)
{
    DaRtSizes sizes;
    if (!da_rt_sizes(&geometry, 1, DaRtBuildFastTrace, sizes))
        return false;
    const u64 scratch = da_align(sizes.build, kAsAlign);
    if (scratch_used + scratch > g_scene.dyn_scratch_size)
        return false;
    if (!(entry.as = da_rt_accel_create(da_align(sizes.result, kAsAlign), false, "rt dynamic blas")))
        return false;
    DaRtBuild build;
    build.dst = entry.as;
    build.geometry = &geometry;
    build.count = 1;
    build.flags = DaRtBuildFastTrace;
    build.scratch = da_rt_address(g_scene.dyn_scratch) + scratch_used;
    section.build(build);
    g_scene.tlas_blas_changed = true;
    scratch_used += scratch;
    entry.built = true;
    g_scene.memory += sizes.result;
    return true;
}

// The chosen roots' parts into candidates; `complete[root]` is false where a part that casts could not be taken (the
// cascades keep such a root whole).
void da_rt_collect_dynamic(xr_vector<DaRtRigidCandidate>& rigid, xr_vector<DaRtSkinCandidate>& skinned, xr_vector<u8>& complete)
{
    struct Walk
    {
        xr_vector<DaRtRigidCandidate>& rigid;
        xr_vector<DaRtSkinCandidate>& skinned;
        float hemi;
        u32 root;
        bool complete{true};

        void lost(CRenderVisual* v)
        {
            if (da_rt_casts_sun_shadow(v))
                complete = false;
        }

        void mesh(CRenderVisual* v, const Fmatrix& world)
        {
            auto* f = smart_cast<Fvisual*>(v);
            ShaderElement* element = da_rt_scene_element(v);
            if (!f || !element || skeleton_part(v))
            {
                if (f && !element)
                    lost(v);
                return;
            }
            DaRtRigidCandidate c{};
            if (!da_rt_engine_mesh(f, element, c.mesh))
                return lost(v);
            c.world = world;
            c.hemi = hemi;
            c.root = root;
            c.casts = da_rt_casts_sun_shadow(v);
            rigid.push_back(std::move(c));
        }

        void part(CRenderVisual* child, CKinematics* parent, const Fmatrix& world)
        {
            CSkeletonX* skeleton = skeleton_part(child);
            auto* f = smart_cast<Fvisual*>(child);
            ShaderElement* element = da_rt_scene_element(child);
            if (!skeleton || !f || !element)
                return lost(child);
            const bool casts = da_rt_casts_sun_shadow(child);
            if (!skeleton->rigid())
            {
                skeleton->listed();
                skinned.push_back({skeleton, f, world, hemi, root, casts});
                return;
            }
            // A part riding one bone: its bind-pose vertices, instanced with the bone's world.
            DaRtRigidCandidate c{};
            u32 first = 0, count = 0;
            if (!da_rt_part_window(f, first, count))
                return lost(child);
            c.mesh.vb = *f->p_rm_Vertices;
            c.mesh.vb_offset = f->vBase * f->vStride;
            c.mesh.vb_serial = f->p_rm_Vertices->Serial();
            c.mesh.stride = f->vStride;
            c.mesh.vertex_count = f->vCount;
            c.mesh.ib = *f->p_rm_Indices;
            c.mesh.ib_serial = f->p_rm_Indices->Serial();
            c.mesh.ib_offset = first * 2;
            c.mesh.index_count = count;
            c.mesh.layout = kSkinnedLayout | f->vStride;
            c.mesh.albedo = da_rt_albedo(element);
            c.mesh.flags = (da_rt_alpha_tested(element) ? kGeomAlpha : 0u) | (element->flags.bEmissive ? kGeomEmissive : 0u);
            c.world.mul_43(world, parent->LL_GetTransform_R(skeleton->rigid_bone()));
            c.hemi = hemi;
            c.root = root;
            c.casts = casts;
            rigid.push_back(std::move(c));
        }

        void visual(CRenderVisual* v, const Fmatrix& world)
        {
            switch (v->Type)
            {
            case MT_HIERRARHY:
                for (CRenderVisual* child : static_cast<FHierrarhyVisual*>(v)->children)
                    visual(child, world);
                return;
            case MT_SKELETON_ANIM:
            case MT_SKELETON_RIGID:
            {
                CKinematics* k = PCKinematics(v);
                if (!k)
                    return;
                for (CRenderVisual* child : k->children)
                    part(child, k, world);
                return;
            }
            case MT_NORMAL:
            case MT_PROGRESSIVE: mesh(v, world); return;
            default: return;
            }
        }
    };

    complete.assign(g_rt_sel.roots.size(), 0);
    for (u32 i = 0; i < g_rt_sel.roots.size(); ++i)
    {
        const DaRtSelection::Root& r = g_rt_sel.roots[i];
        Walk walk{rigid, skinned, r.hemi, i};
        walk.visual(static_cast<CRenderVisual*>(r.visual), r.xform);
        complete[i] = walk.complete ? 1 : 0;
    }
}

// What the rays can meet of the moving scene.
bool da_rt_traceable(const IRenderVisual* visual)
{
    switch (static_cast<const CRenderVisual*>(visual)->Type)
    {
    case MT_HIERRARHY:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    case MT_NORMAL:
    case MT_PROGRESSIVE: return true;
    default: return false;
    }
}

// The skeletons of a visual at this frame's pose: one that no view has walked still holds the pose it was last drawn at.
void da_rt_pose(IRenderVisual* visual)
{
    auto* v = static_cast<CRenderVisual*>(visual);
    if (v->Type == MT_HIERRARHY)
    {
        for (CRenderVisual* child : static_cast<FHierrarhyVisual*>(v)->children)
            da_rt_pose(child);
    }
    else if (CKinematics* skeleton = PCKinematics(v))
        skeleton->CalculateBones(TRUE);
}

void da_rt_select_moving(const DaRtTier& tier, bool shadows)
{
    DaRtSelection& sel = g_rt_sel;
    sel.roots.clear();
    sel.skip.clear();
    sel.skip_visuals.clear();
    sel.actor_skip = false;
    sel.shadows = shadows;
    struct Reached
    {
        IRenderable* renderable;
        float distance;
        bool character;
    };
    const Fvector& camera = Device.vCameraPosition;
    const ScratchScope scratch;
    ScratchVector<ISpatial*> found(scratch);
    ScratchVector<Reached> reached(scratch);
    g_pGamePersistent->SpatialSpace.q_sphere(found, STYPE_RENDERABLE, camera, tier.objects_radius);
    IGameObject* viewer = g_pWorld ? g_pWorld->CurrentViewEntity() : nullptr;
    for (ISpatial* spatial : found)
    {
        IRenderable* renderable = spatial->dcast_Renderable();
        if (!renderable || (viewer && spatial->dcast_GameObject() == viewer))
            continue;
        RenderData& data = renderable->GetRenderData();
        if (!data.visual || !da_rt_traceable(data.visual))
            continue;
        const float distance = camera.distance_to(data.xform.c);
        const bool character = static_cast<CRenderVisual*>(data.visual)->Type == MT_SKELETON_ANIM;
        if (distance > tier.objects_radius || (character && distance > tier.characters_radius))
            continue;
        reached.push_back({renderable, distance, character});
    }
    std::sort(reached.begin(), reached.end(), [](const Reached& a, const Reached& b) {
        return a.distance != b.distance ? a.distance < b.distance : std::less<IRenderable*>()(a.renderable, b.renderable);
    });
    // The nearest characters, characters_most of them, with what they carry; the others are left to their shadow maps
    // whole. Those are not even asked what they show: a character is posed to tell where his gear hangs.
    u32 characters = 0;
    for (const Reached& r : reached)
    {
        if (r.character && characters >= tier.characters_most)
            continue;
        RenderData& data = r.renderable->GetRenderData();
        float hemi = g_rt_scene_limits->object_hemi;
        if (data.pROS)
            hemi = g_surface_light->thing_hemi * static_cast<CROS_impl*>(data.pROS)->peek_hemi();
        // What it shows, all with its distance: the weapon in its hands and its gear cast with it.
        for (const ScenePart& part : data.proxy.ask(*r.renderable))
        {
            if ((part.flags & (ScenePart::Ghost | ScenePart::Unshadowed)) || !da_rt_traceable(part.visual))
                continue;
            da_rt_pose(part.visual);
            sel.roots.push_back({r.renderable, part.visual, part.xform, hemi});
            // (a monster that hides itself shows no body and takes nobody's place)
            if (r.character && part.visual == data.visual)
                ++characters;
        }
    }
    sel.actor_first = u32(sel.roots.size());
    // The player's first-person shadow model, which the spatial database does not hold.
    if (shadows && ps_r__actor_shadow && g_pWorld && g_pWorld->pHUD)
    {
        for (const ScenePart& part : g_pWorld->pHUD->Actor_Shadow_Parts())
        {
            da_rt_pose(part.visual);
            sel.roots.push_back({nullptr, part.visual, part.xform, g_rt_scene_limits->object_hemi});
        }
    }
    if (!shadows)
        return;
    for (u32 i = 0; i < sel.actor_first; ++i)
    {
        if (std::binary_search(g_rt_traced_last.begin(), g_rt_traced_last.end(), sel.roots[i].renderable))
            sel.skip.push_back(sel.roots[i].renderable);
    }
    std::sort(sel.skip.begin(), sel.skip.end());
    sel.skip.erase(std::unique(sel.skip.begin(), sel.skip.end()), sel.skip.end());
    sel.skip_visuals = g_rt_traced_visuals_last;
    sel.actor_skip = sel.actor_first < sel.roots.size() && g_rt_actor_traced_last;
}

// The frame's moving objects, gathered by a worker from Calculate on (da_rt_frame_collect).
struct DaRtCollectJob
{
    TaskHandle task;
    u32 frame{u32(-1)};
    xr_vector<DaRtRigidCandidate> rigid;
    xr_vector<DaRtSkinCandidate> skin;
    xr_vector<u8> complete; // per chosen root
} g_rt_collect;

// The moving objects of this frame into the structures, the tables and the top-level build.
// ---- the voxel terrain ---------------------------------------------------------------------------------------------

void da_rt_release_terrain()
{
    DaRtTerrain& T = g_scene.terrain;
    for (auto& [id, chunk] : T.chunks)
        da_rt_release(chunk.as);
    for (DaRtTerrain::Batch& b : T.batches)
        da_rt_release(b.sizes);
    for (DaRtTerrain::Slot* s : {&T.vertices, &T.indices, &T.palette, &T.ids})
        da_rt_free_bindless(s->index);
    T = {};
}

// The structures of the chunks met for the first time, all in this frame: a chunk without one would be a hole in the
// shadow. Those of a frame share the scratch, part after part.
void da_rt_build_terrain(DaRtSection& section, const DaVoxelRays& rays, const xr_vector<const DaVoxelChunk*>& fresh)
{
    DaRtTerrain& T = g_scene.terrain;
    constexpr u32 flags = DaRtBuildFastTrace | DaRtBuildCompaction;
    const DaRtAddress vb = da_rt_engine_address(rays.vertices), ib = da_rt_engine_address(rays.indices);
    if (!vb || !ib || !da_rt_dyn_scratch(kDynamicScratch))
        return;
    DaRtTerrain::Batch batch;
    batch.sizes = da_rt_size_query(u32(fresh.size()));
    batch.chunks.reserve(fresh.size());
    xr_vector<DaRtTriangles> geometry(fresh.size());
    xr_vector<DaRtBuild> builds;
    builds.reserve(fresh.size());
    u64 scratch_used = 0;
    const auto submit = [&] {
        section.build(builds.data(), u32(builds.size()));
        section.barrier();
        builds.clear();
        scratch_used = 0;
    };
    // The meshes were copied this frame.
    section.barrier();
    for (const DaVoxelChunk* c : fresh)
    {
        DaRtTerrainChunk& chunk = T.chunks[c->id];
        chunk.serial = c->serial;
        DaRtTriangles& g = geometry[batch.chunks.size()];
        g = da_rt_triangles(vb + u64(c->first_vertex) * sizeof(vox_vertex), sizeof(vox_vertex), c->vertices,
            ib + u64(c->first_index) * sizeof(u16), c->indices, false);
        g.snorm16 = true;
        DaRtSizes sizes;
        if (!da_rt_sizes(&g, 1, flags, sizes))
            continue;
        const u64 scratch = da_align(sizes.build, kAsAlign);
        if (scratch > g_scene.dyn_scratch_size)
            continue;
        chunk.size = da_align(sizes.result, kAsAlign);
        if (!(chunk.as = da_rt_accel_create(chunk.size, false, "rt terrain blas")))
        {
            chunk.serial = c->serial - 1;
            chunk.retry = Device.dwFrame + 60;
            continue;
        }
        T.bytes += chunk.size;
        if (scratch_used + scratch > g_scene.dyn_scratch_size)
            submit();
        DaRtBuild& build = builds.emplace_back();
        build.dst = chunk.as;
        build.geometry = &g;
        build.count = 1;
        build.flags = flags;
        build.scratch = da_rt_address(g_scene.dyn_scratch) + scratch_used;
        build.sizes = batch.sizes;
        build.size_index = u32(batch.chunks.size());
        scratch_used += scratch;
        batch.chunks.push_back({c->id, c->serial});
    }
    if (!builds.empty())
        submit();
    if (batch.sizes && !batch.chunks.empty())
    {
        section.copy_sizes(batch.sizes, u32(batch.chunks.size()));
        T.batches.push_back(std::move(batch));
    }
    else
        da_rt_release(batch.sizes);
}

// The oldest batch into structures of their exact size, some two fifths of what they were built in.
void da_rt_compact_terrain(DaRtSection& section)
{
    DaRtTerrain& T = g_scene.terrain;
    if (T.batches.empty())
        return;
    DaRtTerrain::Batch& batch = T.batches.front();
    xr_vector<u64> sizes(batch.chunks.size(), 0);
    if (!da_rt_read_sizes(batch.sizes, sizes.data(), u32(sizes.size())) || std::find(sizes.begin(), sizes.end(), 0ull) != sizes.end())
        return; // the device is not done with it
    for (u32 i = 0; i < batch.chunks.size(); ++i)
    {
        const auto it = T.chunks.find(batch.chunks[i].first);
        if (it == T.chunks.end() || it->second.serial != batch.chunks[i].second || !it->second.as)
            continue;
        DaRtTerrainChunk& chunk = it->second;
        const u64 size = da_align(sizes[i], kAsAlign);
        DaRtAccel* target = size < chunk.size ? da_rt_accel_create(size, false, "rt terrain blas") : nullptr;
        if (!target)
            continue;
        section.compact(target, chunk.as);
        da_rt_release(chunk.as);
        chunk.as = target;
        T.bytes -= chunk.size - size;
        chunk.size = size;
    }
    section.barrier();
    da_rt_release(batch.sizes);
    T.batches.erase(T.batches.begin());
    if (T.batches.empty() && !std::exchange(T.logged, true))
        Msg("* [rt] terrain: %u chunks, %.1f MB", u32(T.chunks.size()), T.bytes / 1048576.0);
}

// The chunks the picture is made of this frame, before the moving objects. How many joined the frame's instances.
u32 da_rt_update_terrain(DaRtSection& section, DaRtFrameDynamic& frame)
{
    DaRtTerrain& T = g_scene.terrain;
    static xr_vector<DaVoxelChunk> chunks;
    DaVoxelRays rays;
    if (!da_voxel_rays(rays, chunks))
    {
        if (!T.chunks.empty())
            da_rt_release_terrain();
        return 0;
    }
    CGpuTimerScope gpu(CGpuTimers::RtSceneBlas);

    // A buffer that grew is another one: a slot of its own, the old one goes when the frames that read it are done.
    const auto slot = [](DaRtTerrain::Slot& s, const void* of) {
        if (s.of == of)
            return false;
        da_rt_free_bindless(s.index);
        const u32 index = da_rt_bindless_alloc(1);
        s = {index == da_rt_bindless_invalid ? nullptr : of, index == da_rt_bindless_invalid ? kNone : index};
        return s.index != kNone;
    };
    if (slot(T.vertices, rays.vertices))
        da_rt_bindless_buffer(T.vertices.index, rays.vertices);
    if (slot(T.indices, rays.indices))
        da_rt_bindless_buffer(T.indices.index, rays.indices);
    if (slot(T.palette, rays.palette))
        da_rt_bindless_buffer(T.palette.index, rays.palette);
    if (slot(T.ids, rays.ids))
        da_rt_bindless_texture(T.ids.index, rays.ids);
    if (T.vertices.index == kNone || T.indices.index == kNone || T.palette.index == kNone || T.ids.index == kNone)
        return 0;
    gvk::Resource* ids = nullptr;
    rays.ids->GetResource(&ids);
    gvk::Resource* const read[] = {rays.vertices, rays.indices, rays.palette, ids};
    section.require_read(read, std::size(read));
    _RELEASE(ids); // (the view keeps it)

    static xr_vector<const DaVoxelChunk*> fresh;
    fresh.clear();
    for (const DaVoxelChunk& c : chunks)
    {
        DaRtTerrainChunk& chunk = T.chunks[c.id];
        chunk.last_frame = Device.dwFrame;
        if (chunk.serial == c.serial || Device.dwFrame < chunk.retry)
            continue;
        if (chunk.as)
        {
            T.bytes -= chunk.size;
            da_rt_release(chunk.as);
        }
        fresh.push_back(&c);
    }
    for (auto it = T.chunks.begin(); it != T.chunks.end();)
    {
        if (it->second.last_frame == Device.dwFrame)
        {
            ++it;
            continue;
        }
        if (it->second.as)
        {
            T.bytes -= it->second.size;
            da_rt_release(it->second.as);
        }
        it = T.chunks.erase(it);
    }
    if (!fresh.empty())
        da_rt_build_terrain(section, rays, fresh);
    da_rt_compact_terrain(section);

    for (const DaVoxelChunk& c : chunks)
    {
        const DaRtTerrainChunk& chunk = T.chunks[c.id];
        if (!chunk.as || frame.instances.size() >= kMaxTerrainInstances)
            continue;
        const u32 id = kInstanceDynamic | kInstanceStill | u32(frame.records.size());
        frame.records.push_back({T.vertices.index, c.first_vertex * u32(sizeof(vox_vertex)), T.indices.index,
            c.first_index * u32(sizeof(u16)), u32(sizeof(vox_vertex)) | (kNormalVoxel << 28), T.palette.index, T.ids.index, kGeomAbsolute});
        // The positions are the structure's as snorm16.
        Fmatrix world;
        const float scale = 32767.f * c.unit;
        world.scale(scale, scale, scale);
        world.translate_over(c.base);
        da_rt_instance(frame.instances.emplace_back(), world, id, kMaskStatic, da_rt_instance_cull_disable, da_rt_address(chunk.as));
        frame.instance_records.push_back({c.base.y, 1.f, 0.f, 0u});
    }
    return u32(frame.instances.size());
}

void da_rt_update_dynamic(DaRtSection& section)
{
    const DaRtTier& tier = da_rt_tier();
    xr_vector<DaRtRigidCandidate>& rigid = g_rt_collect.rigid;
    xr_vector<DaRtSkinCandidate>& skin = g_rt_collect.skin;
    if (g_rt_collect.frame != Device.dwFrame)
    {
        rigid.clear();
        skin.clear();
        da_rt_collect_dynamic(rigid, skin, g_rt_collect.complete);
        skinning_flush();
    }
    // Per chosen root: its candidates, and how many of them reached the top level.
    const u32 roots = u32(g_rt_sel.roots.size());
    xr_vector<u32> expected(roots, 0), added(roots, 0);
    // (the player's parts that cast nothing are left out of the scene: no ray's)
    const auto counted = [](u32 root, bool casts) { return casts || root < g_rt_sel.actor_first; };
    for (const DaRtRigidCandidate& c : rigid)
        expected[c.root] += counted(c.root, c.casts) ? 1u : 0u;
    for (const DaRtSkinCandidate& c : skin)
        expected[c.root] += counted(c.root, c.casts) ? 1u : 0u;

    DaRtFrameDynamic frame;
    const u32 frame_index = Device.dwFrame;
    u64 scratch_used = 0;
    u32 builds = 0;
    // Every new structure this frame shares one scratch: sized for the frame's worst case.
    da_rt_dyn_scratch(kDynamicScratch);
    const u32 terrain = da_rt_update_terrain(section, frame);

    const auto add_instance = [&](const Fmatrix& world, const DaRtGeometryRecord& record, u8 mask, float hemi, DaRtAddress as,
                                  u32 root) {
        // A record without its buffers' slots (the bindless range was full) is left out, not traced.
        if (frame.instances.size() >= terrain + kMaxDynamicInstances || record.vb == kNone || record.ib == kNone || !as)
            return;
        if (root < roots)
            ++added[root];
        const u32 id = kInstanceDynamic | u32(frame.records.size());
        frame.records.push_back(record);
        DaRtInstanceDesc& d = frame.instances.emplace_back();
        da_rt_instance(d, world, id, mask, da_rt_instance_cull_disable, as);
        frame.instance_records.push_back({world.c.y, 0.f, hemi, 0u});
    };

    // Rigid meshes: built once, instanced with this frame's world. Their buffers are looked up every
    // frame the entry is used, so they live at least as long as it does.
    {
    CGpuTimerScope rigid_gpu(CGpuTimers::RtSceneBlas);
    for (DaRtRigidCandidate& c : rigid)
    {
        const DaRtMesh& mesh = c.mesh;
        const DaRtAddress vb = da_rt_engine_address(mesh.vb), ib = da_rt_engine_address(mesh.ib);
        const u32 vb_bindless = da_rt_buffer_slot(mesh.vb, true), ib_bindless = da_rt_buffer_slot(mesh.ib, true);
        if (!vb || !ib || vb_bindless == kNone || ib_bindless == kNone)
            continue;
        DaRtDynBlas& entry = g_scene.dyn_blas[da_rt_key(mesh)];
        entry.last_frame = frame_index;
        if (!entry.built)
        {
            if (builds >= tier.new_objects)
                continue;
            const DaRtTriangles g = da_rt_triangles(vb + mesh.vb_offset, mesh.stride, mesh.vertex_count, ib + mesh.ib_offset,
                mesh.index_count, mesh.flags & kGeomAlpha);
            if (!da_rt_build_rigid(section, entry, g, scratch_used))
                continue;
            ++builds;
            entry.record.vb_offset = mesh.vb_offset;
            entry.record.ib_offset = mesh.ib_offset;
            entry.record.layout = mesh.layout;
            entry.record.layout2 = mesh.layout2;
        }
        if (!entry.as)
            continue;
        DaRtGeometryRecord record = entry.record;
        record.vb = vb_bindless;
        record.ib = ib_bindless;
        record.albedo = da_rt_dynamic_texture(mesh.albedo);
        record.flags = mesh.flags | kGeomAbsolute;
        // The player's shadow model is for the shadow rays alone: a part of it that casts none is no ray's at all.
        const bool actor = c.root >= g_rt_sel.actor_first;
        if (actor && !c.casts)
            continue;
        add_instance(c.world, record, actor ? kMaskActor : c.casts ? kMaskDynamic : kMaskNoShadow, c.hemi,
            da_rt_address(entry.as), c.root);
    }

    }

    // Characters: the structures over the frame's skinned vertices, refitted (rebuilt every 30 frames).
    struct Refit
    {
        DaRtSkinned* entry;
        DaRtTriangles geometry;
        bool update;
    };
    xr_vector<Refit> refits;
    for (const DaRtSkinCandidate& c : skin)
    {
        SkinPlace place;
        u32 first = 0, count = 0;
        if (!da_rt_part_window(c.mesh, first, count) || !c.part->skinned_place(place))
            continue;
        gvk::Buffer* index_buffer = *c.mesh->p_rm_Indices;
        const DaRtAddress vb = da_rt_engine_address(place.vertices), ib = da_rt_engine_address(index_buffer);
        // Looked up every frame the entry is used, so the slots live at least as long as it does.
        const u32 vb_bindless = da_rt_buffer_slot(place.vertices, true, true);
        const u32 ib_bindless = da_rt_buffer_slot(index_buffer, true);
        ShaderElement* element = da_rt_scene_element(c.mesh);
        const u32 albedo = da_rt_dynamic_texture(da_rt_albedo(element));
        if (!vb || !ib || vb_bindless == kNone || ib_bindless == kNone)
            continue;
        const u32 flags = kGeomAbsolute | (da_rt_alpha_tested(element) ? kGeomAlpha : 0u);
        DaRtSkinned& entry = g_scene.skinned[c.mesh];
        entry.last_frame = frame_index;
        // Another part at a reused visual address: a structure sized and built anew, never refitted.
        if (entry.indices_serial != c.mesh->p_rm_Indices->Serial() || entry.vertices != c.mesh->vCount || entry.first != first ||
            entry.count != count || entry.flags != flags)
        {
            da_rt_release(entry.as);
            entry.built = false;
            entry.indices_serial = c.mesh->p_rm_Indices->Serial();
            entry.vertices = c.mesh->vCount;
            entry.first = first;
            entry.count = count;
            entry.flags = flags;
        }
        const u32 offset = place.base * u32(sizeof(SkinnedVertex));
        entry.record = {vb_bindless, offset, ib_bindless, first * 2, kSkinnedLayout | u32(sizeof(SkinnedVertex)), 0xFFFFu,
            albedo, flags};
        Refit& r = refits.emplace_back();
        r.entry = &entry;
        r.geometry = da_rt_triangles(vb + offset, sizeof(SkinnedVertex), entry.vertices, ib + first * 2, count, flags & kGeomAlpha);
        r.update = entry.built && frame_index - entry.built_frame < g_rt_scene_limits->character_updates;
    }
    if (!refits.empty())
    {
        CGpuTimerScope gpu(CGpuTimers::RtSceneBlas);
        // A part posed anew since the frame's flush took its place just now: skinned here, or its structure would be built
        // over whatever lay there. The skinning is complete before the builds read its vertices.
        skinning_flush();
        section.barrier();
        constexpr u32 skinned_flags = DaRtBuildFastBuild | DaRtBuildAllowUpdate;
        xr_vector<DaRtBuild> builds;
        builds.reserve(refits.size());
        for (Refit& r : refits)
        {
            DaRtSkinned& entry = *r.entry;
            if (!entry.as)
            {
                DaRtSizes sizes;
                if (!da_rt_sizes(&r.geometry, 1, skinned_flags, sizes))
                    continue;
                entry.as_size = da_align(sizes.result, kAsAlign);
                entry.build_scratch = da_align(sizes.build, kAsAlign);
                entry.update_scratch = da_align(std::max<u64>(sizes.update, 256), kAsAlign);
                if (!(entry.as = da_rt_accel_create(entry.as_size, false, "rt skinned blas")))
                    continue;
                g_scene.memory += entry.as_size;
                r.update = false;
            }
            const u64 scratch = r.update ? entry.update_scratch : entry.build_scratch;
            if (scratch_used + scratch > g_scene.dyn_scratch_size)
                continue;
            DaRtBuild& build = builds.emplace_back();
            build.dst = entry.as;
            build.src = entry.as;
            build.geometry = &r.geometry;
            build.count = 1;
            build.flags = skinned_flags;
            build.update = r.update;
            build.scratch = da_rt_address(g_scene.dyn_scratch) + scratch_used;
            scratch_used += scratch;
            if (!r.update)
            {
                entry.built = true;
                entry.built_frame = frame_index;
            }
        }
        section.build(builds.data(), u32(builds.size()));
        g_scene.tlas_blas_changed = g_scene.tlas_blas_changed || !builds.empty();
    }
    for (const DaRtSkinCandidate& c : skin)
    {
        const auto it = g_scene.skinned.find(c.mesh);
        if (it == g_scene.skinned.end() || !it->second.built || it->second.last_frame != frame_index)
            continue;
        const bool actor = c.root >= g_rt_sel.actor_first;
        if (actor && !c.casts)
            continue;
        add_instance(c.world, it->second.record, actor ? kMaskActor : c.casts ? kMaskSkinned : kMaskNoShadow, c.hemi,
            da_rt_address(it->second.as), c.root);
    }

    // The buffers the device writes, the skinned vertices among them; the textures when one joined.
    da_rt_require_geometry(section);
    if (g_scene.dyn_textures_added)
    {
        da_rt_require_textures(section);
        g_scene.dyn_textures_added = false;
    }
    // The per-frame tables live in this frame's upload memory. Written before the top level names
    // their records: without them it takes the static instances alone.
    g_scene.binding.tables[2] = 0;
    g_scene.binding.tables[3] = 0;
    u32 dynamic_count = 0;
    if (!frame.records.empty())
    {
        const u64 rb = frame.records.size() * sizeof(DaRtGeometryRecord);
        const u64 ib = frame.instance_records.size() * sizeof(DaRtInstanceRecord);
        const DaRtUpload records = section.upload(rb, 16);
        const DaRtUpload instances = section.upload(ib, 16);
        if (records.cpu && instances.cpu)
        {
            std::memcpy(records.cpu, frame.records.data(), rb);
            std::memcpy(instances.cpu, frame.instance_records.data(), ib);
            g_scene.binding.tables[2] = records.address;
            g_scene.binding.tables[3] = instances.address;
            dynamic_count = u32(frame.instances.size());
        }
    }
    // Every structure written above is complete before the top level reads it.
    section.barrier();
    bool built = false;
    {
        CGpuTimerScope gpu(CGpuTimers::RtSceneTlas);
        da_rt_shed_crowns();
        built = da_rt_build_tlas(section, frame.instances.data(), dynamic_count, true);
    }

    // What the next frame's cascades may leave to the rays: the objects every part of which - their own model's and what
    // they carry - is in this top level, and something of which casts.
    g_rt_traced_last.clear();
    g_rt_traced_visuals_last.clear();
    const bool traced = built && dynamic_count && g_rt_collect.complete.size() == roots;
    bool actor = traced && g_rt_sel.actor_first < roots;
    static xr_vector<std::pair<IRenderable*, u8>> objects; // 1 every root reached, 2 something casts
    objects.clear();
    for (u32 i = 0; i < roots; ++i)
    {
        const bool reached = traced && g_rt_collect.complete[i] && added[i] == expected[i];
        if (i < g_rt_sel.actor_first)
            objects.push_back({g_rt_sel.roots[i].renderable, u8((reached ? 1 : 0) | (expected[i] ? 2 : 0))});
        else if (!reached)
            actor = false;
    }
    std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < objects.size();)
    {
        size_t j = i;
        bool whole = true, casts = false;
        for (; j < objects.size() && objects[j].first == objects[i].first; ++j)
        {
            whole = whole && (objects[j].second & 1);
            casts = casts || (objects[j].second & 2);
        }
        if (whole && casts)
            g_rt_traced_last.push_back(objects[i].first);
        i = j;
    }
    for (u32 i = 0; i < g_rt_sel.actor_first; ++i)
    {
        if (std::binary_search(g_rt_traced_last.begin(), g_rt_traced_last.end(), g_rt_sel.roots[i].renderable))
            g_rt_traced_visuals_last.push_back(g_rt_sel.roots[i].visual);
    }
    std::sort(g_rt_traced_visuals_last.begin(), g_rt_traced_visuals_last.end());
    g_rt_actor_traced_last = actor;
}

// Structures nobody used for a while go (after the GPU is done with them).
void da_rt_evict_dynamic()
{
    const u32 now = Device.dwFrame, kept = g_rt_scene_limits->kept;
    for (auto it = g_scene.dyn_blas.begin(); it != g_scene.dyn_blas.end();)
    {
        if (now - it->second.last_frame > kept)
        {
            da_rt_release(it->second.as);
            it = g_scene.dyn_blas.erase(it);
        }
        else
            ++it;
    }
    for (auto it = g_scene.skinned.begin(); it != g_scene.skinned.end();)
    {
        if (now - it->second.last_frame > kept)
        {
            da_rt_release(it->second.as);
            it = g_scene.skinned.erase(it);
        }
        else
            ++it;
    }
    // The records naming these slots were evicted with them (looked up every frame they are used).
    for (auto it = g_scene.dyn_textures.begin(); it != g_scene.dyn_textures.end();)
    {
        if (now - it->second.last_frame > kept)
        {
            da_rt_free_bindless(it->second.index);
            it = g_scene.dyn_textures.erase(it);
        }
        else
            ++it;
    }
    for (auto it = g_scene.buffers.begin(); it != g_scene.buffers.end();)
    {
        if (it->second.held && now - it->second.last_frame > kept)
        {
            da_rt_free_bindless(it->second.index);
            std::erase(g_scene.written_buffers, static_cast<gvk::Resource*>(it->first));
            it->first->Release();
            it = g_scene.buffers.erase(it);
        }
        else
            ++it;
    }
}
} // namespace

namespace
{
u32 g_rt_scene_epoch{};
} // namespace

u32 da_rt_scene_epoch() { return g_rt_scene_epoch; }

void da_rt_scene_release()
{
    ++g_rt_scene_epoch;
    // What the last scene traced names objects of a scene that is gone (their addresses come back as others').
    g_rt_traced_last.clear();
    g_rt_traced_visuals_last.clear();
    g_rt_actor_traced_last = false;
    // The level stays: its walk is made again when an effect comes back on.
    const bool level = g_scene.level;
    if (!HW.pDevice)
    {
        g_scene = {};
        g_scene.level = level;
        return;
    }
    for (DaRtBlas& blas : g_scene.blases)
    {
        da_rt_release(blas.as);
        da_rt_release(blas.uncompacted);
    }
    da_rt_release_terrain();
    for (auto& [key, entry] : g_scene.dyn_blas)
        da_rt_release(entry.as);
    for (auto& [child, entry] : g_scene.skinned)
    {
        da_rt_release(entry.as);
    }
    for (auto& [texture, slot] : g_scene.dyn_textures)
        da_rt_free_bindless(slot.index);
    for (auto& [buffer, slot] : g_scene.buffers)
    {
        da_rt_free_bindless(slot.index);
        if (slot.held)
            buffer->Release();
    }
    da_rt_free_bindless(g_scene.texture_base, u32(g_scene.textures.size()));
    da_rt_release(g_scene.geometry_table);
    da_rt_release(g_scene.instance_table);
    // The view holds the structure's storage on Vulkan: it goes first.
    if (g_scene.tlas_view)
        g_scene.tlas_view->Release();
    da_rt_release(g_scene.tlas);
    da_rt_release(g_scene.tlas_scratch);
    da_rt_release(g_scene.dyn_scratch);
    g_scene = {};
    g_scene.level = level;
}

void da_rt_textures_replaced()
{
    // The read state of the new textures waits for the next frame's refresh: their writes moved the
    // generation it compares.
    if (g_scene.ready)
        da_rt_repoint_textures();
}

bool da_rt_moving_wanted()
{
    return da_rt_live(RtEffect::AO) || da_rt_live(RtEffect::Reflections) || da_rt_live(RtEffect::Shadows) || da_rt_live(RtEffect::GI);
}

bool da_rt_traced_visual(IRenderVisual* visual)
{
    return visual && std::binary_search(g_rt_sel.skip_visuals.begin(), g_rt_sel.skip_visuals.end(), visual);
}

bool da_rt_traces_moving(IRenderable* root)
{
    return root && std::binary_search(g_rt_sel.skip.begin(), g_rt_sel.skip.end(), root);
}

bool da_rt_traces_actor()
{
    return g_rt_sel.actor_skip;
}

void da_rt_frame_collect()
{
    // Nothing chosen: the cascades draw every moving object.
    g_rt_sel.roots.clear();
    g_rt_sel.skip.clear();
    g_rt_sel.skip_visuals.clear();
    g_rt_sel.actor_skip = false;
    g_rt_sel.actor_first = 0;
    if (!da_rt_available() || !g_scene.level || !g_scene.ready || !da_rt_wanted())
        return;
    if (!da_rt_moving_wanted())
        return;
    // Chosen here, on the main thread, before the sun cascades are drawn: they leave the traced ones to the rays.
    da_rt_select_moving(da_rt_tier(), da_rt_live(RtEffect::Shadows));
    g_rt_collect.frame = Device.dwFrame;
    g_rt_collect.rigid.clear();
    g_rt_collect.skin.clear();
    g_rt_collect.task = TaskScheduler->AddTask("rays: moving objects", [] {
        da_rt_collect_dynamic(g_rt_collect.rigid, g_rt_collect.skin, g_rt_collect.complete);
    });
}

void da_rt_frame_scene(CBackend& cmd_list)
{
    UNUSED(cmd_list);
    // Before any way out: the task writes what is cleared below.
    TaskScheduler->Wait(g_rt_collect.task);
    // Used up by the end of this call on every path: the candidates hold texture references, which must not outlive the
    // level or the resource manager.
    struct CollectDrop
    {
        ~CollectDrop()
        {
            g_rt_collect.rigid.clear();
            g_rt_collect.skin.clear();
            g_rt_collect.frame = u32(-1);
        }
    } collect_drop;
    if (!da_rt_available() || !g_scene.level)
        return;
    if (!da_rt_wanted())
    {
        // Every effect went off: the memory goes back, the level's walk with it.
        if (g_scene.ready)
            Msg("* [rt] scene freed: every ray traced effect is off");
        if (g_scene.ready || g_scene.collected)
            da_rt_scene_release();
        return;
    }
    if (!g_scene.ready)
    {
        // Refused for the memory: another try once its frame comes; failed: none on this level.
        if (g_scene.refused && (!g_rt_retry.frame || Device.dwFrame < g_rt_retry.frame))
            return;
        if (g_scene.refused && g_rt_retry.tries > 2 && g_rt_retry.need)
        {
            u64 budget = 0, usage = 0;
            if (da_rt_video_memory(budget, usage) && budget && (budget > usage ? budget - usage : 0) < g_rt_retry.need)
            {
                g_rt_retry.frame = Device.dwFrame + kRetryIdleFrames;
                return;
            }
        }
        if (!g_scene.collected)
            da_rt_collect();
        g_rt_retry.memory_short = false;
        g_scene.ready = da_rt_scene_build();
        if (!g_scene.ready)
        {
            const bool memory = g_rt_retry.memory_short;
            da_rt_scene_release();
            g_scene.refused = true;
            g_rt_retry.frame =
                memory ? Device.dwFrame + (g_rt_retry.tries < 2 ? kRetryFrames[g_rt_retry.tries] : kRetryIdleFrames) : 0;
            if (!memory)
                Msg("! [rt] no ray traced effects on this level");
            else if (!g_rt_retry.tries)
            {
                Msg("~ [rt] no ray traced effects until the video memory allows");
                gvk::LogMemoryCensus(HW.pDevice);
                RImplementation.Resources->LogTextureUse();
            }
            ++g_rt_retry.tries;
        }
        else
        {
            if (g_rt_retry.tries)
                Msg("* [rt] scene built at try %u", g_rt_retry.tries + 1);
            g_rt_retry = {};
        }
        return;
    }

    // Moving objects: every effect traces them now, the sun's shadow rays included. The voxel terrain's chunks come with them.
    const bool track = da_rt_moving_wanted() || da_voxel_active();
    skinning_flush();
    CGpuTimerScope gpu(CGpuTimers::RtScene);
    DaRtSection section;
    if (!section)
        return;
    da_rt_refresh_textures(section);
    if (track)
        da_rt_update_dynamic(section);
    else
    {
        g_scene.binding.tables[2] = 0;
        g_scene.binding.tables[3] = 0;
        if (g_scene.tlas_dynamic)
        {
            CGpuTimerScope gpu(CGpuTimers::RtSceneTlas);
            da_rt_build_tlas(section, nullptr, 0, false);
        }
    }
    // Eviction releases after the GPU is done; a structure the top level still names was just
    // replaced by this frame's build.
    da_rt_evict_dynamic();
}
} // namespace xray::render

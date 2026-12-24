#pragma once

#include "xrEngine/vis_common.h"

#include "Include/xrRender/RenderVisual.h"

#define VLOAD_NOVERTICES (1 << 0)
// The hands of the player: the motions the game adds to them come with their own.
#define VLOAD_HANDS (1 << 1)

class IParticleCustom;

namespace xray::render
{
// The class itself
class CKinematicsAnimated;
class CKinematics;
struct ModelBase;

struct IRender_Mesh
{
    // format
    ref_geom rm_geom;

    // verts
    VertexStagingBuffer* p_rm_Vertices;
    u32 vBase;
    u32 vCount;
    u32 vStride{};

    // indices
    IndexStagingBuffer* p_rm_Indices;
    u32 iBase;
    u32 iCount;
    u32 dwPrimitives;

    IRender_Mesh()
    {
        p_rm_Vertices   = nullptr;
        vBase           = 0;
        vCount          = 0;
        p_rm_Indices    = nullptr;
        iBase           = 0;
        iCount          = 0;
        dwPrimitives    = 0;
        rm_geom         = nullptr;
    }
    virtual ~IRender_Mesh();

private:
    IRender_Mesh(const IRender_Mesh& other);
    void operator=(const IRender_Mesh& other);
};

// Triangles of a geometry that one visual is.
struct VisualDraw
{
    SGeometry* geometry{};
    u32 base_vertex{};
    u32 vertex_count{};
    u32 start_index{};
    u32 primitive_count{};
};

// The class itself
class dxRender_Visual : public IRenderVisual
{
public:
#ifdef DEBUG
    shared_str dbg_name;
    shared_str getDebugName() override { return dbg_name; }
#endif
public:
    // Common data for rendering
    u32 Type; // visual's type
    vis_data vis; // visibility-data
    ref_shader shader; // pipe state, shared
    // A static caster whose sun shadow ray tracing takes over (set by the RT scene, never on a
    // swaying visual): the near and middle cascades skip it (render-features/raytracing.md 3.5).
    bool rt_static{};
    // The level shader it was compiled with (the index into the level's shader table, 0 = none): the procedural
    // plants key the stock models by their shader strings (da_veg.cpp).
    u16 level_shader{};
    // The model it is an instance of, for the pool (ModelPool.h).
    ModelBase* base{};
    // Its slot in the level's cluster hierarchy (da_clusters.cpp), u32(-1) while it draws as a whole.
    u32 da_cluster{u32(-1)};

    virtual void Render(CBackend& cmd_list, float /*LOD*/, bool use_fast_geo) {} // LOD - Level Of Detail  [0..1], Ignored
    // What the pass that is set draws of a visual which sets nothing of its own before its draw: such draws follow each
    // other as one call. False: the visual is drawn by Render alone.
    virtual bool plain_draw(CBackend& /*cmd_list*/, float /*LOD*/, bool /*use_fast_geo*/, VisualDraw& /*draw*/) { return false; }
    virtual void Load(const char* N, IReader* data, u32 dwFlags);
    virtual void Release(); // Shared memory release
    virtual void Copy(dxRender_Visual* from);
    virtual void Spawn(){};
    virtual void Depart(){};

    vis_data& getVisData() override { return vis; }
    u32 getType() const override { return Type; }
    dxRender_Visual();
    ~dxRender_Visual() override;
};
} // namespace xray::render

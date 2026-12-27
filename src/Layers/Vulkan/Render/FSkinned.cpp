#include "stdafx.h"

#include "xrCore/FMesh.hpp"
#include "FSkinned.h"
#include "ModelRest.h"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Body Part
//////////////////////////////////////////////////////////////////////
void CSkeletonX_PM::Copy(dxRender_Visual* V)
{
    inherited1::Copy(V);
    _Copy(static_cast<CSkeletonX_PM*>(V));
}
void CSkeletonX_ST::Copy(dxRender_Visual* P)
{
    inherited1::Copy(P);
    auto* X = static_cast<CSkeletonX_ST*>(P);
    _Copy(X);
    da_autolod_release(autolod);
    autolod = X->autolod;
    da_autolod_addref(autolod);
    autolod_state = {};
}
CSkeletonX_ST::~CSkeletonX_ST() { da_autolod_release(autolod); }

bool CSkeletonX_ST::coarsest(VisualDraw& draw) const
{
    draw = {rm_geom._get(), vBase, vCount, iBase, dwPrimitives};
    DaAutoLodDraw level;
    const bool settled = !autolod || da_autolod_coarsest(*autolod, level);
    if (level.count)
        draw = {level.geom->_get(), vBase, vCount, level.first[0], level.tris[0]};
    return settled;
}
//////////////////////////////////////////////////////////////////////
void CSkeletonX_PM::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    int lod_id = inherited1::last_lod;
    if (LOD >= 0.f)
    {
        clamp(LOD, 0.f, 1.f);
        lod_id = iFloor((1.f - LOD) * float(nSWI.count - 1) + 0.5f);
        inherited1::last_lod = lod_id;
    }
    VERIFY(lod_id >= 0 && lod_id < int(nSWI.count));
    FSlideWindow& SW = nSWI.sw[lod_id];
    _Render(cmd_list, {&*rm_geom, vBase, SW.num_verts, iBase + SW.offset, SW.num_tris});
}
void CSkeletonX_ST::Render(CBackend& cmd_list, float /*LOD*/, bool use_fast_geo)
{
    // A level of the automatic chain, or two crossfading by complementary dithers in the G-buffer (da_fade.h).
    DaAutoLodDraw draw;
    if (da_autolod_choose(autolod, cmd_list, vis.sphere, autolod_state, draw))
    {
        SGeometry* geom = &**draw.geom;
        // (One that fades for its owner has the dither to itself: of two levels it shows one.)
        if (draw.count == 1 || vis.share < 1.f)
        {
            _Render(cmd_list, {geom, vBase, vCount, draw.first[0], draw.tris[0]});
            return;
        }
        // (A rigid part's draw leaves its bone's world set: the second starts from the model's again.)
        const Fmatrix world = cmd_list.xforms.m_w, world_prev = cmd_list.xforms.m_w_prev;
        cmd_list.LOD.set_fade(draw.t, true);
        _Render(cmd_list, {geom, vBase, vCount, draw.first[0], draw.tris[0]});
        cmd_list.set_xform_world(world);
        cmd_list.xforms.set_W_prev(world_prev);
        cmd_list.LOD.set_fade(1.f - draw.t);
        _Render(cmd_list, {geom, vBase, vCount, draw.first[1], draw.tris[1]});
        cmd_list.LOD.set_fade(1.f);
        return;
    }
    _Render(cmd_list, {&*rm_geom, vBase, vCount, iBase, dwPrimitives});
}
//////////////////////////////////////////////////////////////////////
void CSkeletonX_PM::Load(const char* N, IReader* data, u32 dwFlags)
{
    _Load(N, data, vCount);
    inherited1::Load(N, data, dwFlags | VLOAD_NOVERTICES);
    ModelRest::skinned(false);
    _Load_hw(*this);
}
void CSkeletonX_ST::Load(const char* N, IReader* data, u32 dwFlags)
{
    const SkeletonFileVertices file = _Load(N, data, vCount);
    inherited1::Load(N, data, dwFlags | VLOAD_NOVERTICES);
    ModelRest::skinned(false);
    _Load_hw(*this);
    // A mesh without levels of its own gets the automatic chain (da_autolod.h), built on worker threads.
    request_autolod(file, data);
}

void CSkeletonX_ST::request_autolod(const SkeletonFileVertices& file, IReader* data)
{
    if (!data->find_chunk(OGF_INDICES))
        return;
    const u32 stated = data->r_u32();
    const u32 count = data->whole(stated, sizeof(u16));
    const u16* indices = static_cast<const u16*>(data->pointer());
    if (std::any_of(indices, indices + count, [&](u16 index) { return index >= file.count; }))
        return;
    // Each vertex's bind pose, its attributes (the normal, the tangent, the binormal, the texture coordinates) and its
    // strongest bone.
    struct Attributes
    {
        Fvector frame[3];
        Fvector2 tc;
    };
    static_assert(sizeof(Attributes) == 11 * sizeof(float));
    xr_vector<Fvector> pos(file.count);
    xr_vector<Attributes> attr(file.count);
    xr_vector<u16> bones(file.count);
    for (u32 i = 0; i < file.count; ++i)
    {
        const SkeletonFileVertices::Vertex v = file[i];
        pos[i] = v.P;
        attr[i] = {{v.frame[0], v.frame[1], v.frame[2]}, v.tc};
        bones[i] = v.bone[std::max_element(v.weight, v.weight + kSkinLinks) - v.weight];
    }
    if (rigid() && file.count)
        m_hull = impostor_hull(&pos.data()->x, file.count, indices, count);
    DaAutoLodSource s;
    s.positions = file.count ? &pos.data()->x : nullptr;
    s.attributes = file.count ? &attr.data()->frame[0].x : nullptr;
    s.bones = bones.data();
    s.vertex_count = vCount;
    s.indices = indices;
    s.index_count = count;
    s.radius = vis.sphere.R;
    autolod = da_autolod_request(s);
    ModelRest::chain(autolod, rm_geom);
}
} // namespace xray::render

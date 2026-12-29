// FSkinned.h: the two kinds of a skeleton's parts, with sliding windows and without.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "FVisual.h"
#include "FProgressive.h"
#include "SkeletonX.h"
#include "da_autolod.h"
#include "da_impostor_shape.h"

namespace xray::render
{
class CSkeletonX_ST : public Fvisual, public CSkeletonX
{
    using inherited1 = Fvisual;

public:
    CSkeletonX_ST() {}
    ~CSkeletonX_ST() override;
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;

    // What it draws at its coarsest; the whole mesh, and false, while its chain is being made.
    bool coarsest(VisualDraw& draw) const;
    // Of a rigid part, in its bind pose, as it was loaded: its copies have none.
    const ImpostorHull& hull() const { return m_hull; }

    // A part of that skeleton alone, with no coarser levels.
    static CSkeletonX_ST* made_of(
        const SkinMesh& mesh, const ref_shader& surface, const vis_data& bounds, CKinematics& parent);

protected:
    Faces _Faces() override { return {*this, iBase - p_rm_Indices->First(), iCount}; }

private:
    // The automatic levels of detail (da_autolod.h): the chain its copies share, this instance's choice.
    DaAutoLod* autolod{};
    DaAutoLodState autolod_state;
    ImpostorHull m_hull;

    void request_autolod(const SkeletonFileVertices& file, IReader* data);

    CSkeletonX_ST(const CSkeletonX_ST& other);
    void operator=(const CSkeletonX_ST& other);
};

class CSkeletonX_PM : public FProgressive, public CSkeletonX
{
    using inherited1 = FProgressive;

public:
    CSkeletonX_PM() {}
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;

protected:
    Faces _Faces() override
    {
        return {*this, iBase - p_rm_Indices->First() + nSWI.sw[0].offset, u32(nSWI.sw[0].num_tris) * 3};
    }

private:
    CSkeletonX_PM(const CSkeletonX_PM& other);
    void operator=(const CSkeletonX_PM& other);
};

// The part of a skeleton the visual is, or null.
inline CSkeletonX* skeleton_part(dxRender_Visual* visual)
{
    switch (visual->Type)
    {
    case MT_SKELETON_GEOMDEF_ST: return static_cast<CSkeletonX_ST*>(visual);
    case MT_SKELETON_GEOMDEF_PM: return static_cast<CSkeletonX_PM*>(visual);
    default: return nullptr;
    }
}
} // namespace xray::render

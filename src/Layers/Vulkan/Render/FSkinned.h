// SkeletonX.h: interface for the CSkeletonX class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "FVisual.h"
#include "FProgressive.h"
#include "SkeletonX.h"
#include "da_autolod.h"

struct SEnumVerticesCallback;

namespace xray::render::RENDER_NAMESPACE
{
class CSkeletonX_ext : public CSkeletonX // shared code for SkeletonX derivates
{
protected:
    void _Load_hw(Fvisual& V, void* data) override;

    void _CollectBoneFaces(Fvisual* V, u32 iBase, u32 iCount) override;

    void _EnumBoneVertices(SEnumVerticesCallback& C, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount) const;

private:
    template <typename T>
    void _CollectBoneFacesHW(u16* indices, Fvisual* V, u32 iCount);

    template <typename T>
    void _FillVerticesHW(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size,
        Fvisual* V, u16* indices, CBoneData::FacesVec& faces);

protected:
    void _FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size,
        Fvisual* V, u16 bone_id, u32 iBase, u32 iCount) override;

    BOOL _PickBone(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, Fvisual* V,
        u16 bone_id, u32 iBase, u32 iCount) override;
};

class CSkeletonX_ST : public Fvisual, public CSkeletonX_ext
{
    using inherited1 = Fvisual;
    using inherited2 = CSkeletonX_ext;

public:
    CSkeletonX_ST() {}
    ~CSkeletonX_ST() override;
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;
    void Release() override;
    void AfterLoad(CKinematics* parent, u16 child_idx) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;
    BOOL PickBone(
        IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id) override;
    void FillVertices(
        const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16 bone_id) override;

private:
    // The automatic levels of detail (da_autolod.h): the chain its copies share, this instance's choice.
    DaAutoLod* autolod{};
    DaAutoLodState autolod_state;

    void request_autolod(const void* verts, IReader* data);

    CSkeletonX_ST(const CSkeletonX_ST& other);
    void operator=(const CSkeletonX_ST& other);
};

class CSkeletonX_PM : public FProgressive, public CSkeletonX_ext
{
    using inherited1 = FProgressive;
    using inherited2 = CSkeletonX_ext;

public:
    CSkeletonX_PM() {}
    ~CSkeletonX_PM() override {}
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;
    void Release() override;
    void AfterLoad(CKinematics* parent, u16 child_idx) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;
    BOOL PickBone(
        IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id) override;
    void FillVertices(
        const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16 bone_id) override;

private:
    CSkeletonX_PM(const CSkeletonX_PM& other);
    void operator=(const CSkeletonX_PM& other);
};
} // namespace xray::render::RENDER_NAMESPACE

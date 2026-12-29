#include "stdafx.h"
#pragma hdrstop

#include "Bone.hpp"
#include "xrCore/xrDebug_macros.h"
#include "xrCommon/math_funcs_inline.h"

#define BONE_VERSION 0x0002
//------------------------------------------------------------------------------
#define BONE_CHUNK_VERSION 0x0001
#define BONE_CHUNK_DEF 0x0002
#define BONE_CHUNK_BIND_POSE 0x0003
#define BONE_CHUNK_MATERIAL 0x0004
#define BONE_CHUNK_SHAPE 0x0005
#define BONE_CHUNK_IK_JOINT 0x0006
#define BONE_CHUNK_MASS 0x0007
#define BONE_CHUNK_FLAGS 0x0008
#define BONE_CHUNK_IK_JOINT_BREAK 0x0009
#define BONE_CHUNK_IK_JOINT_FRICTION 0x0010

static const Fobb dummy = Fobb().identity();

const Fobb& CBone::get_obb() const { return dummy; }

static void add_branch(Fbox& all, const IBoneData& bone, const Fmatrix& place)
{
    const Fobb& box = bone.get_obb();
    if (box.m_halfsize.square_magnitude() > EPS_S)
    {
        const Fvector &half = box.m_halfsize, &at = box.m_translate;
        for (u32 corner = 0; corner < 8; ++corner)
        {
            Fvector point = at;
            point.mad(box.m_rotate.i, corner & 1 ? half.x : -half.x);
            point.mad(box.m_rotate.j, corner & 2 ? half.y : -half.y);
            point.mad(box.m_rotate.k, corner & 4 ? half.z : -half.z);
            place.transform_tiny(point);
            all.modify(point);
        }
    }
    for (u16 i = 0; i < bone.GetNumChildren(); ++i)
    {
        const IBoneData& below = bone.GetChild(i);
        add_branch(all, below, Fmatrix().mul_43(place, below.get_bind_transform()));
    }
}

Fbox branch_box(const IBoneData& bone)
{
    Fbox all;
    all.invalidate();
    add_branch(all, bone, Fidentity);
    return all;
}

bool SBoneShape::Valid() const
{
    switch (type)
    {
    case stBox:
        return !fis_zero(box.m_halfsize.x) && !fis_zero(box.m_halfsize.y) && !fis_zero(box.m_halfsize.z);
    case stSphere: return !fis_zero(sphere.R);
    case stCylinder:
        return !fis_zero(cylinder.m_height) && !fis_zero(cylinder.m_radius) &&
            !fis_zero(cylinder.m_direction.square_magnitude());
    default:
        return true;
    }
}

bool SJointIKData::Import(IReader& F, u16 vers)
{
    type = (EJointType)F.r_u32();
    F.r(limits, sizeof(SJointLimit) * 3);
    spring_factor = F.r_float();
    damping_factor = F.r_float();
    ik_flags.flags = F.r_u32();
    break_force = F.r_float();
    break_torque = F.r_float();

    if (vers > 0)
        friction = F.r_float();

    return true;
}

CBone::CBone()
{
    construct();
    rest_length = 0;
    SelfID = -1;
    parent = nullptr;

    ResetData();
}

void CBone::ResetData()
{
    IK_data.Reset();
    game_mtl = "default_object";
    shape.Reset();

    mass = 10.f;
    center_of_mass.set(0.f, 0.f, 0.f);
}

void CBone::Save(IWriter& F)
{
    F.open_chunk(BONE_CHUNK_VERSION);
    F.w_u16(BONE_VERSION);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_DEF);
    F.w_stringZ(name);
    F.w_stringZ(parent_name);
    F.w_stringZ(wmap);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_BIND_POSE);
    F.w_fvector3(rest_offset);
    F.w_fvector3(rest_rotate);
    F.w_float(rest_length);
    F.close_chunk();

    SaveData(F);
}

[[maybe_unused]] void CBone::Load_1(IReader& F)
{
    R_ASSERT(F.find_chunk(BONE_CHUNK_VERSION));
    u16 ver = F.r_u16();

    if ((ver != 0x0001) && (ver != BONE_VERSION))
        return;

    R_ASSERT(F.find_chunk(BONE_CHUNK_DEF));
    F.r_stringZ(name);
    xr_strlwr(name);
    F.r_stringZ(parent_name);
    xr_strlwr(parent_name);
    F.r_stringZ(wmap);

    R_ASSERT(F.find_chunk(BONE_CHUNK_BIND_POSE));
    F.r_fvector3(rest_offset);
    F.r_fvector3(rest_rotate);
    rest_length = F.r_float();

    if (ver == 0x0001)
        std::swap(rest_rotate.x, rest_rotate.y);

    LoadData(F);
}

void CBone::SaveData(IWriter& F)
{
    F.open_chunk(BONE_CHUNK_DEF);
    F.w_stringZ(name);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_MATERIAL);
    F.w_stringZ(game_mtl);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_SHAPE);
    F.w(&shape, sizeof(SBoneShape));
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_FLAGS);
    F.w_u32(IK_data.ik_flags.get());
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_IK_JOINT);
    F.w_u32(IK_data.type);
    F.w(IK_data.limits, sizeof(SJointLimit) * 3);
    F.w_float(IK_data.spring_factor);
    F.w_float(IK_data.damping_factor);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_IK_JOINT_BREAK);
    F.w_float(IK_data.break_force);
    F.w_float(IK_data.break_torque);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_IK_JOINT_FRICTION);
    F.w_float(IK_data.friction);
    F.close_chunk();

    F.open_chunk(BONE_CHUNK_MASS);
    F.w_float(mass);
    F.w_fvector3(center_of_mass);
    F.close_chunk();
}

void CBone::LoadData(IReader& F)
{
    R_ASSERT(F.find_chunk(BONE_CHUNK_DEF));
    F.r_stringZ(name);
    xr_strlwr(name);

    R_ASSERT(F.find_chunk(BONE_CHUNK_MATERIAL));
    F.r_stringZ(game_mtl);

    R_ASSERT(F.find_chunk(BONE_CHUNK_SHAPE));
    F.r(&shape, sizeof(SBoneShape));

    if (F.find_chunk(BONE_CHUNK_FLAGS))
        IK_data.ik_flags.assign(F.r_u32());

    R_ASSERT(F.find_chunk(BONE_CHUNK_IK_JOINT));
    IK_data.type = (EJointType)F.r_u32();
    F.r(IK_data.limits, sizeof(SJointLimit) * 3);
    IK_data.spring_factor = F.r_float();
    IK_data.damping_factor = F.r_float();

    if (F.find_chunk(BONE_CHUNK_IK_JOINT_BREAK))
    {
        IK_data.break_force = F.r_float();
        IK_data.break_torque = F.r_float();
    }

    if (F.find_chunk(BONE_CHUNK_IK_JOINT_FRICTION))
    {
        IK_data.friction = F.r_float();
    }

    if (F.find_chunk(BONE_CHUNK_MASS))
    {
        mass = F.r_float();
        F.r_fvector3(center_of_mass);
    }
}

void CBoneData::CalculateM2B(const Fmatrix& parent)
{
    // Build matrix
    m2b_transform.mul_43(parent, bind_transform);

    // Calculate children
    for (CBoneData* c : children)
        c->CalculateM2B(m2b_transform);

    m2b_transform.invert();
}

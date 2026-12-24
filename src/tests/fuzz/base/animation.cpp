// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Motions, bones and the effects made of curves.
#include "../fuzz.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/Envelope.hpp"
#include "xrCore/Animation/Motion.hpp"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/PostProcess/PostProcess.hpp"

namespace
{
constexpr pcstr bone_names[] = {"root", "spine", "hand"};

vecBones& skeleton()
{
    static vecBones bones = [] {
        vecBones made;
        for (u16 id = 0; id < std::size(bone_names); ++id)
        {
            CBoneData* bone = xr_new<CBoneData>(id);
            bone->name = bone_names[id];
            bone->SetParentID(id ? u16(id - 1) : BI_NONE);
            bone->bind_transform.identity();
            made.push_back(bone);
        }
        return made;
    }();
    return bones;
}

void curve(CMemoryWriter& file, u32 keys)
{
    file.w_u8(1);
    file.w_u8(1);
    file.w_u16(u16(keys));
    for (u32 key = 0; key < keys; ++key)
    {
        file.w_float(float(key));
        file.w_float(float(key) * .5f);
        file.w_u8(key % 2 ? 4 : 0);
        if (key % 2 == 0)
            for (int i = 0; i < 7; ++i)
                file.w_u16(32768);
    }
}
} // namespace

FUZZ(motions)
{
    fuzz::Stream file(bytes);
    motions_value motions{};
    motions.load("foreign.omf", file, skeleton());
}
SEEDS(motions)
{
    constexpr u32 frames = 4;
    CMemoryWriter file;
    file.open_chunk(OGF_S_MOTIONS);
    file.open_chunk(0);
    file.w_u32(2);
    file.close_chunk();
    for (u32 motion = 0; motion < 2; ++motion)
    {
        file.open_chunk(motion + 1);
        file.w_stringZ(motion ? "walk" : "idle");
        file.w_u32(frames);
        for (u32 bone = 0; bone < std::size(bone_names); ++bone)
        {
            const u8 flags = bone == 0 ? flTKeyPresent : bone == 1 ? flTKeyPresent | flTKey16IsBit : flRKeyAbsent;
            file.w_u8(flags);
            if (!(flags & flRKeyAbsent))
                file.w_u32(0);
            for (u32 key = 0; key < (flags & flRKeyAbsent ? 1 : frames); ++key)
                file.w_u64(0x7fff'0000'0000'0000u + key);
            if (flags & flTKeyPresent)
            {
                file.w_u32(0);
                for (u32 key = 0; key < frames * 3 * (flags & flTKey16IsBit ? 2 : 1); ++key)
                    file.w_u8(u8(key));
                file.w_fvector3({1.f, 1.f, 1.f});
            }
            file.w_fvector3({0.f, 1.f, 0.f});
        }
        file.close_chunk();
    }
    file.close_chunk();
    file.open_chunk(OGF_S_SMPARAMS);
    file.w_u16(xrOGF_SMParamsVersion);
    file.w_u16(1);
    file.w_stringZ("whole");
    file.w_u16(u16(std::size(bone_names)));
    for (u32 bone = 0; bone < std::size(bone_names); ++bone)
    {
        file.w_stringZ(bone_names[bone]);
        file.w_u32(bone);
    }
    file.w_u16(2);
    for (u16 motion = 0; motion < 2; ++motion)
    {
        file.w_stringZ(motion ? "walk" : "idle");
        file.w_u32(motion ? 0 : esmFX);
        file.w_u16(0);
        file.w_u16(motion);
        for (int i = 0; i < 4; ++i)
            file.w_float(1.f);
        file.w_u32(1);
        file.w_string("step");
        file.w_u32(1);
        file.w_float(0.f);
        file.w_float(1.f);
    }
    file.close_chunk();
    seeds.add(file);
}

FUZZ(object_motion)
{
    fuzz::Stream file(bytes);
    COMotion motion;
    if (!motion.Load(file))
        return;
    Fvector place, turn;
    for (const float time : {0.f, .3f, 1.f, 100.f})
        motion._Evaluate(time, place, turn);
    motion.GetLength();
}
SEEDS(object_motion)
{
    CMemoryWriter file;
    file.w_stringZ("camera");
    file.w_u32(0);
    file.w_u32(30);
    file.w_float(30.f);
    file.w_u16(5);
    for (int channel = 0; channel < 6; ++channel)
        curve(file, 3);
    seeds.add(file);
}

FUZZ(skeleton_motion)
{
    fuzz::Stream file(bytes);
    CSMotion motion;
    motion.Load(file);
}
SEEDS(skeleton_motion)
{
    CMemoryWriter file;
    file.w_stringZ("walk");
    file.w_u32(0);
    file.w_u32(30);
    file.w_float(30.f);
    file.w_u16(7);
    file.w_u8(0);
    file.w_u16(0);
    for (int i = 0; i < 4; ++i)
        file.w_float(1.f);
    file.w_u16(1);
    file.w_stringZ("root");
    file.w_u8(0);
    for (int channel = 0; channel < 6; ++channel)
        curve(file, 2);
    file.w_u32(0);
    seeds.add(file);
}

FUZZ(curve_text)
{
    fuzz::Stream file(bytes);
    CEnvelope curve;
    curve.LoadA(file);
    curve.Evaluate(.5f);
}
SEEDS(curve_text)
{
    seeds.add("{ Envelope\r\n2\r\nKey 1 0 0 0 0 0 0 0 0\r\nKey 2 1 3 0 0 0 0 0 0\r\nBehaviors 1 1\r\n}\r\n");
}

FUZZ(bone)
{
    fuzz::Stream file(bytes);
    CBone bone;
    bone.Load_1(file);
}
SEEDS(bone)
{
    CBone bone;
    bone.SetName("root");
    CMemoryWriter file;
    bone.Save(file);
    seeds.add(file);
}

FUZZ(post_effect)
{
    const std::string path = fuzz::game_folder() + "foreign.ppe";
    fuzz::write(path, bytes);
    BasicPostProcessAnimator effect;
    effect.Load(path.c_str(), false);
    SPPInfo info;
    for (const float step : {0.f, .1f, 1.f})
        effect.Process(step, info);
}
SEEDS(post_effect)
{
    CMemoryWriter file;
    file.w_u32(2);
    for (int parameter = 0; parameter < 3; ++parameter)
    {
        file.w_float(0.f);
        for (int channel = 0; channel < 3; ++channel)
            curve(file, 2);
    }
    for (int parameter = 3; parameter < 11; ++parameter)
        curve(file, 3);
    file.w_stringZ("grade\\grade_a");
    seeds.add(file);
}

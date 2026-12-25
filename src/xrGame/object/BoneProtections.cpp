#include "StdAfx.h"
#include "object/BoneProtections.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/xr_object.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
using combat::BoneArmour;
using ArmourTable = SBoneProtections::Table;

IKinematics& skeleton_of(const IGameObject& body)
{
    IKinematics* kinematics = smart_cast<IKinematics*>(body.Visual());
    R_ASSERT2(kinematics, body.cNameVisual().c_str());
    return *kinematics;
}

float number(const shared_str& line, int item)
{
    string256 buffer;
    return float(atof(_GetItem(line.c_str(), item, buffer)));
}

// Calls `line(bone, value)` for every bone the section names, with BI_NONE for the word on the rest. A line about a bone the
// model lacks says nothing about the model.
template <typename Line>
void for_each_bone(const shared_str& section, IKinematics& kinematics, Line&& line)
{
    for (const auto& [name, value] : pSettings->r_section(section).Data)
    {
        if (!xr_strcmp(name.c_str(), SBoneProtections::HIT_FRACTION) ||
            !xr_strcmp(name.c_str(), SBoneProtections::HIT_FRACTION_NPC))
        {
            continue;
        }

        const bool rest = !xr_strcmp(name.c_str(), "default");
        const u16 bone = rest ? BI_NONE : kinematics.LL_BoneID(name);
        if (rest || bone != BI_NONE)
            line(bone, value);
#ifdef DEBUG
        else
            Msg("! [%s] protects the bone [%s], which the model lacks", section.c_str(), name.c_str());
#endif
    }
}

void follow_rest(ArmourTable& table)
{
    for (BoneArmour& bone : table.bones)
        if (!bone.named)
            bone = table.rest;
}

ArmourTable make_table(const shared_str& section, IKinematics& kinematics)
{
    ArmourTable table;
    table.bones.resize(kinematics.LL_BoneCount());

    for_each_bone(section, kinematics, [&](u16 bone, const shared_str& value)
    {
        BoneArmour& entry = bone == BI_NONE ? table.rest : table.bones[bone];
        if (entry.named)
            return;
        entry = {number(value, 0), number(value, 1), number(value, 2) > 0.5f, bone != BI_NONE};
    });
    follow_rest(table);
    return table;
}
} // namespace

void SBoneProtections::reload(const shared_str& bone_sect, const IGameObject& body)
{
    if (m_hitFracType != HitFractionActorCS && m_hitFracType != HitFractionActorCOP)
    {
        if (pSettings->line_exist(bone_sect, HIT_FRACTION_NPC))
        {
            m_hitFracType = HitFractionNPC;
            m_fHitFrac = pSettings->r_float(bone_sect, HIT_FRACTION_NPC);
        }
        else if (pSettings->line_exist(bone_sect, HIT_FRACTION))
        {
            m_hitFracType = HitFraction;
            m_fHitFrac = pSettings->r_float(bone_sect, HIT_FRACTION);
        }
        else
        {
            const bool is_cop = GMLib.GetLibraryVersion() >= GAMEMTL_VERSION_COP;

            m_hitFracType     = is_cop ? HitFractionNPC : HitFraction;
            m_fHitFrac        = 0.1f;
        }
    }

    // Settings that changed since make another table.
    static combat::SharedTables<std::tuple<shared_str, shared_str, u32>, Table> tables;
    m_bones = tables.get({body.cNameVisual(), bone_sect, pSettings->revision()},
        [&] { return make_table(bone_sect, skeleton_of(body)); });
}

void SBoneProtections::add(const shared_str& bone_sect, const IGameObject& body)
{
    if (m_hitFracType == HitFractionNPC)
        m_fHitFrac += pSettings->read_if_exists<float>(bone_sect, HIT_FRACTION_NPC, 0.0f);
    else if (m_hitFracType == HitFraction)
        m_fHitFrac += pSettings->read_if_exists<float>(bone_sect, HIT_FRACTION, 0.0f);

    IKinematics& kinematics = skeleton_of(body);
    auto table = std::make_shared<Table>(*m_bones);
    table->bones.resize(std::max(table->bones.size(), size_t(kinematics.LL_BoneCount())), table->rest);

    // What is added to a bone without a word of its own makes one that owes nothing to the word on the rest.
    for_each_bone(bone_sect, kinematics, [&](u16 bone, const shared_str& value)
    {
        BoneArmour& entry = bone == BI_NONE ? table->rest : table->bones[bone];
        if (bone != BI_NONE && !entry.named)
            entry = {.named = true};
        entry.protection += number(value, 0);
        entry.armour += number(value, 1);
    });
    follow_rest(*table);
    m_bones = std::move(table);
}

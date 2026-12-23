#include "StdAfx.h"
#include "BoneProtections.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

namespace
{
// A line about a bone the model lacks says nothing about the model.
u16 named_bone(IKinematics& kinematics, const shared_str& section, const shared_str& name)
{
    const u16 bone = kinematics.LL_BoneID(name);
#ifdef DEBUG
    if (bone == BI_NONE)
        Msg("! [%s] protects the bone [%s], which the model lacks", section.c_str(), name.c_str());
#endif
    return bone;
}
} // namespace

SBoneProtections::BoneProtection SBoneProtections::of(u16 bone_id) const
{
    auto it = m_bones_koeff.find(bone_id);
    if (it == m_bones_koeff.end())
        it = m_bones_koeff.find(BI_NONE);
    return it != m_bones_koeff.end() ? it->second : BoneProtection{};
}

float SBoneProtections::getBoneProtection(u16 bone_id) const { return of(bone_id).koeff; }
float SBoneProtections::getBoneArmor(u16 bone_id) const { return of(bone_id).armor; }
bool SBoneProtections::getBonePassBullet(u16 bone_id) const { return of(bone_id).BonePassBullet; }

void SBoneProtections::reload(const shared_str& bone_sect, IKinematics* kinematics)
{
    VERIFY(kinematics);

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

    m_bones_koeff.clear();
    m_bones_koeff[BI_NONE] = BoneProtection{};

    CInifile::Sect& protections = pSettings->r_section(bone_sect);
    for (const auto& [name, value] : protections.Data)
    {
        if (xr_strcmp(name.c_str(), HIT_FRACTION) == 0)
            continue;
        if (xr_strcmp(name.c_str(), HIT_FRACTION_NPC) == 0)
            continue;

        string256 buffer;

        BoneProtection BP
        {
            .koeff = (float)atof(_GetItem(value.c_str(), 0, buffer)),
            .armor = (float)atof(_GetItem(value.c_str(), 1, buffer)),
            .BonePassBullet = (bool)(atof(_GetItem(value.c_str(), 2, buffer)) > 0.5f),
        };

        if (xr_strcmp(name.c_str(), "default") == 0)
        {
            m_bones_koeff[BI_NONE] = BP;
        }
        else if (const u16 bone_id = named_bone(*kinematics, bone_sect, name); bone_id != BI_NONE)
            m_bones_koeff.emplace(bone_id, BP);
    }
}

void SBoneProtections::add(const shared_str& bone_sect, IKinematics* kinematics)
{
    VERIFY(kinematics);

    if (m_hitFracType == HitFractionNPC)
        m_fHitFrac += pSettings->read_if_exists<float>(bone_sect, HIT_FRACTION_NPC, 0.0f);
    else if (m_hitFracType == HitFraction)
        m_fHitFrac += pSettings->read_if_exists<float>(bone_sect, HIT_FRACTION, 0.0f);

    CInifile::Sect& protections = pSettings->r_section(bone_sect);
    for (const auto& [name, value] : protections.Data)
    {
        if (xr_strcmp(name.c_str(), HIT_FRACTION) == 0)
            continue;
        if (xr_strcmp(name.c_str(), HIT_FRACTION_NPC) == 0)
            continue;

        string256 buffer;
        if (xr_strcmp(name.c_str(), "default") == 0)
        {
            BoneProtection& BP = m_bones_koeff[BI_NONE];
            BP.koeff += (float)atof(_GetItem(value.c_str(), 0, buffer));
            BP.armor += (float)atof(_GetItem(value.c_str(), 1, buffer));
        }
        else if (const u16 bone_id = named_bone(*kinematics, bone_sect, name); bone_id != BI_NONE)
        {
            BoneProtection& BP = m_bones_koeff[bone_id];
            BP.koeff += (float)atof(_GetItem(value.c_str(), 0, buffer));
            BP.armor += (float)atof(_GetItem(value.c_str(), 1, buffer));
        }
    }
}

////////////////////////////////////////////////////////////////////////////
//	Module 		: damage_manager.cpp
//	Created 	: 02.10.2001
//  Modified 	: 19.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Damage manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/damage_manager.h"
#include "xrEngine/xr_object.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

namespace
{
using combat::BoneDamage;
using DamageTable = combat::BoneTable<BoneDamage>;

BoneDamage read_damage(const shared_str& line)
{
    string32 buffer;
    const auto number = [&](int item) { return float(atof(_GetItem(line.c_str(), item, buffer))); };

    BoneDamage damage;
    damage.hit = number(0);
    damage.motion = float(atoi(_GetItem(line.c_str(), 1, buffer)));
    damage.wound = number(2);
    damage.aimed = _GetItemCount(line.c_str()) < 4 ? damage.hit : number(3);
    return damage;
}

DamageTable make_damage(IKinematics* kinematics, const shared_str& visual, const shared_str& section, const CInifile* ini)
{
    DamageTable table;
    if (ini && ini->line_exist(section, "default"))
    {
        const BoneDamage rest = read_damage(ini->r_string(section, "default"));
        table.rest.hit = rest.hit;
        table.rest.wound = rest.wound;
    }
    if (!kinematics)
        return table;

    table.bones.resize(kinematics->LL_BoneCount(), table.rest);
    if (!ini)
        return table;

    for (const auto& [name, value] : ini->r_section(section).Data)
    {
        if (!xr_strcmp(name.c_str(), "default"))
            continue;

        const u16 bone = kinematics->LL_BoneID(name);
        if (bone == BI_NONE)
        {
            Msg("! [%s] speaks of the bone [%s], which the model [%s] lacks", section.c_str(), name.c_str(), visual.c_str());
            continue;
        }
        const BoneDamage& damage = table.bones[bone] = read_damage(value);
        R_ASSERT3(bone || (!fis_zero(damage.hit) && !fis_zero(damage.wound)),
            "hit_scale and wound_scale for root bone cannot be zero", section.c_str());
    }
    return table;
}
} // namespace

IFactoryObject* CDamageManager::_construct()
{
    m_object = smart_cast<IGameObject*>(this);
    VERIFY(m_object);
    return (m_object);
}

void CDamageManager::reload(LPCSTR section, CInifile const* ini)
{
    if (!ini || !ini->section_exist(section))
    {
        m_section = nullptr;
        m_model_section = nullptr;
    }
    else if (ini == pSettings)
    {
        m_section = section;
        m_model_section = nullptr;
    }
    else
    {
        m_model_section = section;
    }
    resolve();
}

void CDamageManager::reload(LPCSTR section, LPCSTR line, CInifile const* ini)
{
    if (ini && ini->section_exist(section) && ini->line_exist(section, line))
        reload(ini->r_string(section, line), ini);
    else
        reload(section, nullptr);
}

void CDamageManager::resolve()
{
    IKinematics* kinematics = smart_cast<IKinematics*>(m_object->Visual());
    const CInifile* model = kinematics ? kinematics->LL_UserData() : nullptr;
    const bool by_model = model && m_model_section.size() && model->section_exist(m_model_section);
    const CInifile* ini = by_model ? model : m_section.size() ? pSettings : nullptr;
    const shared_str& section = by_model ? m_model_section : m_section;
    m_visual = m_object->cNameVisual();

    // Settings that changed since make another table; the data of a model never change.
    static combat::SharedTables<std::tuple<shared_str, shared_str, u32>, DamageTable> tables;
    m_bones = tables.get({m_visual, section, by_model ? 0 : pSettings->revision()},
        [&] { return make_damage(kinematics, m_visual, section, ini); });
}

const BoneDamage& CDamageManager::of(u16 bone)
{
    // A script may give the object another model.
    if (!m_bones || m_visual != m_object->cNameVisual())
        resolve();
    return m_bones->of(bone);
}

void CDamageManager::HitScale(u16 bone, float& hit_scale, float& wound_scale, bool aim_bullet)
{
    const BoneDamage& damage = of(bone);
    hit_scale = damage.share(aim_bullet);
    wound_scale = damage.wound;
}

float CDamageManager::HitMotion(u16 bone) { return of(bone).motion; }

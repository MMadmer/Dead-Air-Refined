////////////////////////////////////////////////////////////////////////////
//	Module 		: damage_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 19.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Damage manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/combat/Damage.h"

class IGameObject;

// What a hit to each bone of the object's model takes. The table belongs to the model and the section, not to the object.
class CDamageManager
{
    using Table = combat::BoneTable<combat::BoneDamage>;

    std::shared_ptr<const Table> m_bones;
    IGameObject* m_object{};
    // The model the table is of, and where its lines are: in the game's configs, or in the data of the model itself, which
    // has the first word when its section is named.
    shared_str m_visual;
    shared_str m_section;
    shared_str m_model_section;

public:
    virtual ~CDamageManager() = default;
    virtual IFactoryObject* _construct();
    virtual void reload(LPCSTR section, CInifile const* ini);
    virtual void reload(LPCSTR section, LPCSTR sub_section, CInifile const* ini);

    void HitScale(u16 bone, float& hit_scale, float& wound_scale, bool aim_bullet = false);
    // Which of the damage motions answers a hit to the bone.
    float HitMotion(u16 bone);

private:
    const combat::BoneDamage& of(u16 bone);
    void resolve();
};

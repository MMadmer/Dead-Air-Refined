#include "StdAfx.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "object/Entity.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "Include/xrRender/Kinematics.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrCore/PostProcess/PPInfo.hpp"
#include "object/GameObject.h"

// проверить, находится ли объект entity на ноде
// возвращает позицию объекта, если он находится на ноде, или центр его ноды
Fvector get_valid_position(const CEntity* entity, const Fvector& actual_position)
{
    if (ai().level_graph().valid_vertex_id(entity->ai_location().level_vertex_id()) &&
        ai().level_graph().valid_vertex_position(entity->Position()) &&
        ai().level_graph().inside(entity->ai_location().level_vertex_id(), entity->Position()))
        return (actual_position);
    else
        return (ai().level_graph().vertex_position(entity->ai_location().level_vertex()));
}

// возвращает true, если объект entity находится на ноде
bool object_position_valid(const CEntity* entity)
{
    return (ai().level_graph().valid_vertex_id(entity->ai_location().level_vertex_id()) &&
        ai().level_graph().valid_vertex_position(entity->Position()) &&
        ai().level_graph().inside(entity->ai_location().level_vertex_id(), entity->Position()));
}

Fvector get_bone_position(IGameObject* object, LPCSTR bone_name)
{
    IKinematics* kinematics = smart_cast<IKinematics*>(object->Visual());
    const u16 bone_id = kinematics->LL_BoneID(bone_name);

    // the bone name comes from monster descriptions; a miss yields BI_NONE and a matrix
    // read far past the bone array - the object position is the nearest honest answer
    if (bone_id == BI_NONE || bone_id >= kinematics->LL_BoneCount())
    {
        static u32 hits = 0;
        ++hits;
        if (hits <= 10 || (hits % 500) == 0)
            Msg("! Bone '%s' is not in the model, using object position (case %u)", bone_name, hits);
        return object->Position();
    }

    CBoneInstance& bone = kinematics->LL_GetBoneInstance(bone_id);

    Fmatrix global_transform;
    global_transform.mul(object->XFORM(), bone.mTransform);

    return (global_transform.c);
}

Fvector get_head_position(IGameObject* object)
{
    pcstr bone_name = "bip01_head";
    if (CBaseMonster* monster = smart_cast<CBaseMonster*>(object))
    {
        bone_name = monster->get_head_bone_name();
    }

    return get_bone_position(object, bone_name);
}

SPPInfo read_picture(pcstr section)
{
    const auto color = [section](pcstr line, SPPInfo::SColor& value)
    {
        scan(pSettings->r_string(section, line), value.r, ',', value.g, ',', value.b);
    };

    SPPInfo picture;
    picture.duality.h = pSettings->r_float(section, "duality_h");
    picture.duality.v = pSettings->r_float(section, "duality_v");
    picture.gray = pSettings->r_float(section, "gray");
    picture.blur = pSettings->r_float(section, "blur");
    picture.noise.intensity = pSettings->r_float(section, "noise_intensity");
    picture.noise.grain = pSettings->r_float(section, "noise_grain");
    picture.noise.fps = pSettings->r_float(section, "noise_fps");
    VERIFY(!fis_zero(picture.noise.fps));

    color("color_base", picture.color_base);
    color("color_gray", picture.color_gray);
    color("color_add", picture.color_add);
    return picture;
}

#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_eat_drag.h"
#include "xrPhysics/IPHCapture.h"
#include "object/CaptureBoneCallback.h"
#include "Include/xrRender/Kinematics.h"
#include "Common/Noncopyable.hpp"
#include "xrCore/Memory/Scratch.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/state.h"
#include "base/ai_space.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/cover_point.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "xrEngine/ObjectRef.h"
#include "creature/ai/monsters/states/monster_meal.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStateGroupDrag::initialize()
{
    inherited::initialize();
    IKinematics* K = object->EatedCorpse->Visual()->dcast_PKinematics();
    VERIFY(K);
    CInifile* ini = K->LL_UserData();
    VERIFY(ini);

    if (!ini->section_exist("capture_used_bones") || !ini->line_exist("capture_used_bones", "bones"))
    {
        m_failed = true;
        return;
    }
    pcstr const bones = ini->r_string("capture_used_bones", "bones");

    const int bone_number = _GetItemCount(bones);
    const ScratchScope scratch;
    ScratchVector<u16> vbones(scratch, bone_number);
    for (int i = 0; i < bone_number; ++i)
    {
        string32 sbone;
        vbones.push_back(K->LL_BoneID(_GetItem(bones, i, sbone)));
        VERIFY(vbones.back() != BI_NONE);
    }
    struct callback : public CPHCaptureBoneCallback
    {
        IKinematics* m_K;
        u16 const* use_bones;
        int m_bone_number;
        callback(IKinematics* K, u16 const* ub, int const& bone_number)
            : m_K(K), use_bones(ub), m_bone_number(bone_number)
        {
        }

        bool operator()(u16 bone) override
        {
            u16 bi = bone;
            for (; m_K->LL_GetBoneRoot() != bi;)
            {
                struct cmp_pred
                {
                    cmp_pred(u16 i) : m_id(i) {}
                    u16 m_id;
                    bool operator()(u16 id) { return id == m_id; }
                } cmp(bi);

                u16 const* use_bones_end = use_bones + m_bone_number;
                if (std::find_if(use_bones, use_bones_end, cmp) != use_bones_end)
                    return (true);

                bi = m_K->LL_GetData(bi).GetParentID();
            }
            return false;
        }
    } cb(K, vbones.data(), bone_number);

    object->character_physics_support()->movement()->PHCaptureObject(
        const_cast<CEntityAlive*>(object->EatedCorpse.get()), &cb);

    m_failed = false;

    IPHCapture* capture = object->character_physics_support()->movement()->PHCapture();
    if (capture && !capture->Failed())
    {
        m_cover_vertex_id = object->Home->get_place_in_min_home();
        if (m_cover_vertex_id != u32(-1))
        {
            m_cover_position = ai().level_graph().vertex_position(m_cover_vertex_id);
        }
        else
            m_cover_position = object->Position();
        if (m_cover_vertex_id == u32(-1) ||
            object->Position().distance_to(m_cover_position) < g_monster_meal->dragged_within ||
            !object->Home->at_min_home(m_cover_position))
        {
            const CCoverPoint* point = object->CoverMan->find_cover(
                object->Home->get_home_point(), g_monster_ways->home_cover_from, object->Home->get_min_radius());
            if (point)
            {
                m_cover_vertex_id = point->level_vertex_id();
                if (m_cover_vertex_id != u32(-1))
                {
                    m_cover_position = ai().level_graph().vertex_position(m_cover_vertex_id);
                }
            }
        }
    }
    else
        m_failed = true;
    m_corpse_start_position = object->EatedCorpse->Position();
    object->path().prepare_builder();
}

void CStateGroupDrag::execute()
{
    if (m_failed)
        return;

    object->set_action(ACT_DRAG);
    object->anim().SetSpecParams(ASP_MOVE_BKWD);

    if (m_cover_vertex_id != u32(-1))
    {
        object->path().set_target_point(m_cover_position, m_cover_vertex_id);
    }
    else
    {
        object->path().set_retreat_from_point(object->EatedCorpse->Position());
    }

    object->path().set_generic_parameters();
    object->anim().accel_activate(eAT_Calm);
}

void CStateGroupDrag::finalize()
{
    inherited::finalize();

    if (object->character_physics_support()->movement()->PHCapture())
        object->character_physics_support()->movement()->PHReleaseObject();
}

void CStateGroupDrag::critical_finalize()
{
    inherited::critical_finalize();

    if (object->character_physics_support()->movement()->PHCapture())
        object->character_physics_support()->movement()->PHReleaseObject();
}

bool CStateGroupDrag::check_completion()
{
    if (m_failed)
    {
        return true;
    }

    if (!object->character_physics_support()->movement()->PHCapture())
    {
        return true;
    }

    if (m_cover_vertex_id != u32(-1))
    { // valid vertex so wait path end
        if (object->Position().distance_to(m_cover_position) < g_monster_meal->dragged_within)
            return true;
    }
    else
    { // invalid vertex so check distanced that passed
        if (m_corpse_start_position.distance_to(object->Position()) > object->Home->get_min_radius())
            return true;
    }

    return false;
}

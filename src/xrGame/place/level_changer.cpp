////////////////////////////////////////////////////////////////////////////
//	Module 		: level_changer.cpp
//	Created 	: 10.07.2003
//  Modified 	: 10.07.2003
//	Author		: Dmitriy Iassenev
//	Description : Level change object
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "place/level_changer.h"
#include "player/Actor.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/Level.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"

#include "object/triggers/LevelTriggers.h"
#include "xrEngine/xr_collide_form.h"
#include "alife/xms_world.h"
#include "object/Entity.h"
#include "base/ShapeData.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCDB/ICollisionForm.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\level_crossing.ltx
struct LevelCrossing
{
    float asks_again;

    void Read(const Tuning::Section& in) { in(asks_again, "asks_again"); }
};
const Tuning::Table<LevelCrossing> g_level_crossing{"engine_level_crossing"};
} // namespace

// The changers of the level that is played: the world rules open and close them (xms_world.cpp).
xr_vector<CLevelChanger*> g_lchangers;

CLevelChanger::~CLevelChanger() {}
void CLevelChanger::Center(Fvector& C) const { XFORM().transform_tiny(C, GetCForm()->getSphere().P); }
float CLevelChanger::Radius() const { return GetCForm()->getRadius(); }
void CLevelChanger::net_Destroy()
{
    inherited::net_Destroy();
    std::erase(g_lchangers, this);
}
#define DEF_INVITATION "level_changer_invitation"

bool CLevelChanger::net_Spawn(CSE_Abstract* DC)
{
    m_entrance_time = 0;
    m_b_enabled = true;
    m_invite_str = DEF_INVITATION;
    CSE_Abstract* l_tpAbstract = (CSE_Abstract*)(DC);
    CSE_ALifeLevelChanger* l_tpALifeLevelChanger = smart_cast<CSE_ALifeLevelChanger*>(l_tpAbstract);
    R_ASSERT(l_tpALifeLevelChanger);

    m_game_vertex_id = l_tpALifeLevelChanger->m_tNextGraphID;
    m_level_vertex_id = l_tpALifeLevelChanger->m_dwNextNodeID;
    m_position = l_tpALifeLevelChanger->m_tNextPosition;
    m_angles = l_tpALifeLevelChanger->m_tAngles;

    m_bSilentMode = !!l_tpALifeLevelChanger->m_bSilentMode;
    if (ai().get_level_graph())
    {
        // XXX: this information should be computed in xrAI
        const u32 level_vertex = ai().level_graph().vertex(u32(-1), Position());
        ai_location().level_vertex(level_vertex);

        // vertex() returns u32(-1) for a position outside the level graph, which is common
        // for changers placed at the very border of a level. cross_table().vertex() only
        // VERIFYes the index, so in release an invalid id reads far past the mapped file.
        // The server entity carries a precomputed game vertex, use it as the fallback.
        if (ai().level_graph().valid_vertex_id(level_vertex))
            ai_location().game_vertex(ai().cross_table().vertex(level_vertex).game_vertex_id());
        else
        {
            ai_location().game_vertex(l_tpALifeLevelChanger->m_tGraphID);
            Msg("! Level changer [%s] id [%u] is outside the level graph at [%.2f][%.2f][%.2f], "
                "game vertex taken from spawn (%u)",
                l_tpALifeLevelChanger->name_replace(), u32(l_tpALifeLevelChanger->ID), VPUSH(Position()),
                u32(l_tpALifeLevelChanger->m_tGraphID));
        }
    }

    SetCForm(xr_new<CCF_Shape>(this, l_tpALifeLevelChanger->volume()));

    BOOL bOk = inherited::net_Spawn(DC);
    if (bOk)
        setEnabled(TRUE);
    g_lchangers.push_back(this);
    // the mode's world closes what it closes (XMS world rules); a world that says
    // nothing about transitions leaves the changer alone
    XmsWorld::Apply(*this);
    return (bOk);
}

void CLevelChanger::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    LevelTriggers::look(*this);
    update_actor_invitation();
}
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
void CLevelChanger::entered(IGameObject*)
{
    if (m_bSilentMode)
    {
        if (m_b_enabled)
            Level().ChangeLevel(m_game_vertex_id, m_level_vertex_id, m_position, m_angles);
        return;
    }
    AskCrossing();
}

void CLevelChanger::AskCrossing()
{
    screen::ask_crossing({
        .game_vertex = m_game_vertex_id,
        .level_vertex = m_level_vertex_id,
        .position = m_position,
        .angles = m_angles,
        .back = RejectPlace(),
        .question = m_invite_str,
        .allowed = m_b_enabled,
    });
    m_entrance_time = Device.fTimeGlobal;
}

std::optional<screen::Placement> CLevelChanger::RejectPlace() const
{
    if (!m_ini_file || !m_ini_file->section_exist("pt_move_if_reject"))
        return {};

    const CPatrolPath* const path =
        ai().patrol_paths().path(m_ini_file->r_string("pt_move_if_reject", "path"));
    VERIFY(path);
    screen::Placement back{path->vertex(0)->data().position(), {}};
    Fvector look;
    look.sub(path->vertex(1)->data().position(), back.position);
    look.getHP(back.angles.y, back.angles.x);
    return back;
}

bool CLevelChanger::takes(IGameObject* thing)
{
    const CActor* actor = smart_cast<CActor*>(thing);
    return actor && actor->g_Alive();
}

void CLevelChanger::update_actor_invitation()
{
    if (m_bSilentMode)
        return;
    for (IGameObject* object : visitors())
    {
        CActor* l_tpActor = smart_cast<CActor*>(object);
        VERIFY(l_tpActor);

        if (!l_tpActor->g_Alive())
            continue;

        if (m_entrance_time + g_level_crossing->asks_again < Device.fTimeGlobal)
        {
            AskCrossing();
        }
    }
}

void CLevelChanger::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    output_packet.w_stringZ(m_invite_str);
    output_packet.w_u8(m_b_enabled ? 1 : 0);
}

void CLevelChanger::load(IReader& input_packet)
{
    inherited::load(input_packet);
    input_packet.r_stringZ(m_invite_str);
    m_b_enabled = !!input_packet.r_u8();
    // a quest may have opened or closed the way since this object was saved: the
    // world state is the authority, the saved flag only its last copy
    XmsWorld::Apply(*this);
}

bool CLevelChanger::net_SaveRelevant()
{
    if (!m_b_enabled || m_invite_str != DEF_INVITATION)
        return TRUE;
    else
        return inherited::net_SaveRelevant();
}

// CustomMonster.cpp: implementation of the CCustomMonster class.
//
//////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "base/ai_debug.h"
#include "creature/CustomMonster.h"
#include "object/seats/Seat.h"
#include "object/frame_systems.h"
#include "base/ai_space.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "object/space_restrictor.h"
#include "Include/xrRender/Kinematics.h"
#include "creature/detail_path_manager.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/sound_memory_manager.h"
#include "creature/enemy_manager.h"
#include "item/item_manager.h"
#include "creature/danger_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/game_graph.h"
#include "creature/movement_manager.h"
#include "creature/seats/SeatDriver.h"
#include "object/EntityCondition.h"
#include "creature/sound_player.h"
#include "object/Level.h"
#include "object/material_manager.h"
#include "creature/sound_user_data_visitor.h"
#include "base/mt_config.h"
#include "object/PHMovementControl.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/client_spawn_manager.h"
#include "creature/moving_object.h"

// Lain: added
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCore/_vector3d_ext.h"
#include "xrPhysics/IPHWorld.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/perception/sight.h"
#include "base/ai_monster_space.h"
#include "Common/world/BodyFrame.h"
#include "creature/danger_object.h"
#include "object/Entity.h"
#include "base/Hit.h"
#include "object/PhysicsShellHolder.h"
#include "level/restricted_object.h"
#include "object/visual_memory_params.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "alife/alife_movement_manager_holder.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrCore/Tuning.h"

#include <array>

namespace
{
// What is the same for everybody who lives in the Zone.
struct Creatures
{
    u32 shortest_ms, longest_ms, frame_at_most_ms;
    float sleeps_through, fight_scale;
    float fog_density_factor;
    float view_aspect, view_near;
    float grass_breadth, grass_press;
    float middle;

    void Read(const Tuning::Section& in)
    {
        in(shortest_ms, "shortest_ms", 1);
        in(longest_ms, "longest_ms", 1);
        in(sleeps_through, "sleeps_through");
        in(fight_scale, "fight_scale");
        in(frame_at_most_ms, "frame_at_most_ms");
        in(fog_density_factor, "fog_density_factor");
        in(view_near, "view_near", EPS);
        in(grass_breadth, "grass_breadth");
        in(grass_press, "grass_press");
        in(middle, "middle");
        // The eyes of a person are the same.
        in.beside("engine_stalker")(view_aspect, "view_aspect", EPS);
    }
};
const Tuning::Table<Creatures> g_creatures{"engine_creatures"};

// How the name of a gait goes on: ahead, back, to the left, to the right.
struct GaitNames
{
    std::array<shared_str, 4> ways;
    void Read(const Tuning::Section& in) { in(ways, "ways"); }
};
const Tuning::Table<GaitNames> g_gait_names{"engine_creature_gaits"};
} // namespace

void SetActorVisibility(u16 who, float value);
extern int g_AI_inactive_time;

Flags32 psAI_Flags = {aiObstaclesAvoiding | aiUseSmartCovers};

void CCustomMonster::SAnimState::Create(IKinematicsAnimated* K, LPCSTR base)
{
    char buf[128];
    const auto& ways = g_gait_names->ways;
    fwd = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base, ways[0].c_str()));
    back = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base, ways[1].c_str()));
    ls = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base, ways[2].c_str()));
    rs = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base, ways[3].c_str()));
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CCustomMonster::CCustomMonster()
    : m_eye(this, *this)
{
    m_sound_user_data_visitor = nullptr;
    m_memory_manager = nullptr;
    m_movement_manager = nullptr;
    m_sound_player = nullptr;
    m_invulnerable = false;
    m_moving_object = nullptr;
}

CCustomMonster::~CCustomMonster()
{
    xr_delete(m_sound_user_data_visitor);
    xr_delete(m_memory_manager);
    xr_delete(m_movement_manager);
    xr_delete(m_sound_player);

    Level().client_spawn_manager().clear(ID());
}

void CCustomMonster::Load(LPCSTR section)
{
    inherited::Load(section);

    if (character_physics_support())
    {
        material().Load(section);
        character_physics_support()->movement()->Load(section);
    }

    memory().Load(section);
    movement().Load(section);

    for (const CreatureDrives::Kind* const kind : drive_kinds())
    {
        m_drives.push_back(kind->make(*this));
        m_drives.back()->load(section);
    }
    m_drive = m_drives.front().get();
    //////////////////////////////////////////////////////////////////////////

    ///////////
    // m_PhysicMovementControl: General

    //// m_PhysicMovementControl: BOX

    //// m_PhysicMovementControl: BOX

    //// m_PhysicMovementControl: Foots

    //// m_PhysicMovementControl: Crash speed and mass

    // m_PhysicMovementControl: Frictions
    ////////

    Position().y += EPS_L;

    eye_fov = pSettings->r_float(section, "eye_fov");
    eye_range = pSettings->r_float(section, "eye_range");

    // Health & Armor
    //	fArmor					= 0;

}

void CCustomMonster::reinit()
{
    CScriptEntity::reinit();
    CEntityAlive::reinit();

    if (character_physics_support())
        material().reinit();

    movement().reinit();
    sound().reinit();

    m_client_update_delta = 0;
    m_last_client_update_time = Device.dwTimeGlobal;

    m_dwLastUpdateTime = 0xffffffff;
    m_tEyeShift.set(0, 0, 0);

    //////////////////////////////////////////////////////////////////////////
    // Critical Wounds
    //////////////////////////////////////////////////////////////////////////

    m_critical_wound_type = u32(-1);
    m_last_hit_time = 0;
    m_critical_wound_accumulator = 0.f;
    m_critical_wound_threshold = pSettings->r_float(cNameSect(), "critical_wound_threshold");
    m_critical_wound_decrease_quant = pSettings->r_float(cNameSect(), "critical_wound_decrease_quant");

    if (m_critical_wound_threshold >= 0)
        load_critical_wound_bones();
    //////////////////////////////////////////////////////////////////////////
    m_update_rotation_on_frame = true;

    m_drive = m_drives.front().get();
    for (const auto& drive : m_drives)
        drive->reinit();
}

std::span<const CreatureDrives::Kind* const> CCustomMonster::drive_kinds() const
{
    static const CreatureDrives::Kind* const walks[] = {CreatureDrives::find("walk")};
    return walks;
}

void CCustomMonster::move_by(CreatureDrive& drive)
{
    if (m_drive == &drive)
        return;
    m_drive->leave();
    m_drive = &drive;
    m_drive->enter();
    movement().on_carried_away();
}

void CCustomMonster::reload(LPCSTR section)
{
    sound().reload(section);
    CEntityAlive::reload(section);

    if (character_physics_support())
        material().reload(section);

    movement().reload(section);
    load_killer_clsids(section);

    m_far_plane_factor = READ_IF_EXISTS(pSettings, r_float, section, "far_plane_factor", 1.f);
    m_fog_density_factor =
        READ_IF_EXISTS(pSettings, r_float, section, "fog_density_factor", g_creatures->fog_density_factor);

    m_panic_threshold = pSettings->r_float(section, "panic_threshold");
}

void CCustomMonster::net_Export(NET_Packet& P) // export to server
{
    export_state(P);
}

void CCustomMonster::export_state(NET_Packet& P) const
{
    const SRotation& torso = Orientation();
    P.w_float(GetfHealth());
    P.w_u32(Level().timeServer());
    P.w_u8(0);
    P.w_vec3(Position());
    P.w_float(movement().m_body.current.yaw);
    P.w_float(torso.yaw);
    P.w_float(torso.pitch);
    P.w_float(torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));
}

void CCustomMonster::export_game_vertex(NET_Packet& P) const
{
    const GameGraph::_GRAPH_ID vertex_id = ai_location().game_vertex_id();
    const float distance = ai().game_graph().valid_vertex_id(vertex_id) ?
        Position().distance_to(ai().game_graph().vertex(vertex_id)->level_point()) :
        0.f;
    P.w(&vertex_id, sizeof(vertex_id));
    P.w(&vertex_id, sizeof(vertex_id));
    P.w_float(distance);
    P.w_float(distance);
}

void CCustomMonster::shedule_Update(u32 DT)
{
    VERIFY(!g_Alive() || processing_enabled());
    VERIFY(_valid(Position()));

    float dt = float(DT) / 1000.f;
    // *** general stuff
    if (g_Alive())
    {
        ask_sight();
        memory().update(sight_time(dt));
    }
    inherited::shedule_Update(DT);

    // Queue setup
    if (dt > g_creatures->sleeps_through)
        return;

    m_dwCurrentTime = Device.dwTimeGlobal;

    VERIFY(_valid(Position()));
    // here is monster AI call
    m_fTimeUpdateDelta = dt;
    Level().AIStats.Think.Begin();
    if (sitting())
        think_in_seat();
    else if (GetScriptControl())
        ProcessScripts();
    else
    {
        if (Device.dwFrame > spawn_time() + g_AI_inactive_time)
            Think();
    }
    m_dwLastUpdateTime = Device.dwTimeGlobal;
    Level().AIStats.Think.End();

    // Look and action streams
    if (conditions().health() > 0 && !sitting())
    {
        Exec_Action(dt);
        VERIFY(_valid(Position()));
        drive().update();
    }
    m_pose.add(Level().timeServer(), movement().m_body.current.yaw, movement().m_body.current.pitch);
}

// A fight is followed as if it were half as far.
float CCustomMonster::shedule_Scale() const
{
    const float scale = inherited::shedule_Scale();
    const bool fights = g_Alive() && (memory().enemy().selected() || is_base_monster_with_enemy());
    return fights ? scale * g_creatures->fight_scale : scale;
}

// A look is worth as much as the turn is long, and the vision sections are written for turns by the distance alone: one who
// is followed closer than that thinks sooner and sees no worse.
float CCustomMonster::sight_time(const float turn) const
{
    return std::max(turn, float(shedule.Period(scale_by_distance())) / 1000.f);
}

void CCustomMonster::update_sound_player() { sound().update(client_update_fdelta()); }
#include "xrEngine/Environment.h"
#include "object/presence.h"

void CCustomMonster::UpdateCL()
{
    m_client_update_delta = std::min(Device.dwTimeGlobal - m_last_client_update_time, g_creatures->frame_at_most_ms);
    m_last_client_update_time = Device.dwTimeGlobal;

    if (g_Alive() && sitting().on_feet())
    {
        CPHMovementControl* const walks = character_physics_support() ? character_physics_support()->movement() : nullptr;
        presence::tell({.object = ID(),
            .kind = Presence::Kind::Creature,
            .place = Position(),
            .mass = walks ? walks->GetMass() : 0.f,
            .breadth = g_creatures->grass_breadth,
            .press = g_creatures->grass_press});
    }

    inherited::UpdateCL();

    CScriptEntity::process_sound_callbacks();

    if (g_mt_config.test(mtSoundPlayer))
        GameFrame::creatures.add<&CCustomMonster::update_sound_player>(this, this);
    else
    {
        update_sound_player();
    }

    m_dwCurrentTime = Device.dwTimeGlobal;
    m_pose.update(Level().timeServer());

    if (sitting())
        ride();
    else if (g_Alive() && !held())
    {
        Fvector position = Position();
        UpdatePositionAnimation(position);

        if (!animation_movement_controlled())
        {
            if (m_update_rotation_on_frame)
                drive().stand(position, m_pose.yaw(), m_pose.pitch());
            else
                drive().stand(position);
        }
    }

    update_animation_movement_controller();
}

void CCustomMonster::UpdatePositionAnimation(Fvector& position)
{
    position = drive().move(client_update_fdelta());

    if (!bfScriptAnimation())
        SelectAnimation(XFORM().k, movement().detail().direction(), movement().speed());
}

void CCustomMonster::ask_sight() { GameFrame::sight.ask(m_eye); }

bool CCustomMonster::eye_open() const { return g_Alive(); }

Fvector CCustomMonster::eye_place()
{
    IKinematics* V = smart_cast<IKinematics*>(Visual());
    V->CalculateBones();
    Fmatrix& mEye = V->LL_GetTransform(u16(eye_bone));
    Fmatrix X;
    X.mul_43(XFORM(), mEye);
    VERIFY(_valid(mEye));

    const MonsterSpace::SBoneRotation& rotation = head_orientation();

    VERIFY(_valid(rotation.current.yaw));
    VERIFY(_valid(rotation.current.pitch));

    eye_matrix = drive().looking(rotation.current.yaw, rotation.current.pitch);
    eye_matrix.c.add(X.c, m_tEyeShift);

    VERIFY(_valid(eye_matrix));
    return eye_matrix.c;
}

void CCustomMonster::update_range_fov(float& new_range, float& new_fov, float start_range, float start_fov)
{
    const float standard_far_plane = eye_range;

    float current_fog_density = env::frame().weather.fog_density;
    // 0=no_fog, 1=full_fog, >1 = super-fog
    float current_far_plane = env::frame().weather.far_plane;
    // 300=standart, 50=super-fog

    new_fov = start_fov;
    new_range = start_range * (std::min(m_far_plane_factor * current_far_plane, standard_far_plane) / standard_far_plane) *
        (1.f / (1.f + m_fog_density_factor * current_fog_density));
}

Fmatrix CCustomMonster::eye_view()
{
    float new_range = eye_range, new_fov = eye_fov;
    update_range_fov(new_range, new_fov, memory().visual().current_state().m_max_view_distance * eye_range, eye_fov);
    Fmatrix project, view, full;
    view.build_camera_dir(eye_matrix.c, eye_matrix.k, eye_matrix.j);
    project.build_projection(deg2rad(new_fov), 1, g_creatures->view_near, new_range);
    full.mul(project, view);
    return full;
}

Perception::Watcher::Rays CCustomMonster::eye_rays()
{
    const Seat* const seat = sitting().seat();
    return {memory().visual().transparency_threshold(), CDB::OPT_CULL, seat ? &seat->object() : nullptr};
}

void CCustomMonster::UpdateCamera()
{
    float new_range = eye_range, new_fov = eye_fov;
    if (g_Alive())
        update_range_fov(
            new_range, new_fov, memory().visual().current_state().m_max_view_distance * eye_range, eye_fov);
    CameraPose view;
    view.place(eye_matrix);
    view.fov = new_fov;
    view.aspect = g_creatures->view_aspect;
    view.far_plane = new_range;
    g_pGameLevel->Cameras().update(view, this, ViewOf::Another, Rigid::Nothing);
}

void CCustomMonster::HitSignal(float /**perc**/, Fvector& /**vLocalDir**/, IGameObject* /**who**/) {}
void CCustomMonster::Die(IGameObject* who)
{
    inherited::Die(who);
    movement().on_death();
    drive().gone();
    SetActorVisibility(ID(), 0.f);
}

bool CCustomMonster::net_Spawn(CSE_Abstract* DC)
{
    memory().reload(cNameSect().c_str());
    memory().reinit();

    if (!movement().net_Spawn(DC) || !inherited::net_Spawn(DC) || !CScriptEntity::net_Spawn(DC))
        return false;

    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;
        // enable react to sound only if alive
        if (g_Alive())
            self->GetSpatialData().type |= STYPE_REACTTOSOUND;
    }

    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeMonsterAbstract* E = smart_cast<CSE_ALifeMonsterAbstract*>(e);

    eye_matrix.identity();
    movement().m_body.current.yaw = movement().m_body.target.yaw = -E->o_torso.yaw;
    movement().m_body.current.pitch = movement().m_body.target.pitch = 0;
    SetfHealth(E->get_health());
    if (!g_Alive())
    {
        set_death_time();
        //		Msg						("%6d : Object [%d][%s][%s] is spawned
        // DEAD",Device.dwTimeGlobal,ID(),*cName(),*cNameSect());
    }

    if (ai().get_level_graph() && UsedAI_Locations() && (e->ID_Parent == 0xffff))
    {
        if (ai().game_graph().valid_vertex_id(E->m_tGraphID))
            ai_location().game_vertex(E->m_tGraphID);

        if (ai().game_graph().valid_vertex_id(E->m_tNextGraphID) &&
            (ai().game_graph().vertex(E->m_tNextGraphID)->level_id() == ai().level_graph().level_id()) &&
            movement().restrictions().accessible(ai().game_graph().vertex(E->m_tNextGraphID)->level_vertex_id()))
            movement().set_game_dest_vertex(E->m_tNextGraphID);

        if (movement().restrictions().accessible(ai_location().level_vertex_id()))
            movement().set_level_dest_vertex(ai_location().level_vertex_id());
        else
        {
            Fvector dest_position;
            const Fvector vertex_pos = ai().level_graph().vertex_position(ai_location().level_vertex_id());
            const u32 level_vertex_id = movement().restrictions().accessible_nearest(vertex_pos, dest_position);

            const bool vertex_id_is_valid = ai().level_graph().valid_vertex_id(level_vertex_id);
            VERIFY(vertex_id_is_valid);
            if (vertex_id_is_valid)
            {
                movement().set_level_dest_vertex(level_vertex_id);
                movement().detail().set_dest_position(dest_position);
            }
        }
    }

    // Eyes
    eye_bone = smart_cast<IKinematics*>(Visual())->LL_BoneID(pSettings->r_string(cNameSect(), "bone_head"));

    m_pose.reset(Level().timeServer(), -E->o_torso.yaw, 0.f);

    setVisible(TRUE);
    setEnabled(TRUE);

    // Sheduler
    shedule.t_min = g_creatures->shortest_ms;
    shedule.t_max = g_creatures->longest_ms;

    m_moving_object = xr_new<moving_object>(this);

    return true;
}

void CCustomMonster::Exec_Action(float /**dt**/) {}
// void CCustomMonster::Hit(float P, Fvector &dir,IGameObject* who, s16 element,Fvector position_in_object_space, float
// impulse, ALife::EHitType hit_type)
void CCustomMonster::Hit(SHit* pHDS)
{
    if (!invulnerable())
        inherited::Hit(pHDS);
}

void CCustomMonster::net_Destroy()
{
    if (g_pGamePersistent && g_pGamePersistent->HasEffects())
        g_pGamePersistent->Effects().far_life().object_goes(*this);
    drive().gone();
    inherited::net_Destroy();
    CScriptEntity::net_Destroy();
    sound().unload();
    movement().net_Destroy();

    GameFrame::creatures.cancel<&CCustomMonster::update_sound_player>(this);
    m_eye.clear();

    xr_delete(m_moving_object);

    SetActorVisibility(ID(), 0.0f);
}

bool CCustomMonster::UsedAI_Locations() { return true; }
Fvector CCustomMonster::up() const { return drive().frame().up; }

bool CCustomMonster::feel_touch_on_contact(IGameObject* O)
{
    const CSpaceRestrictor* const custom_zone = anomaly_of(O);
    if (!custom_zone)
        return true;

    Fsphere sphere;
    sphere.P = Position();
    sphere.R = EPS_L;
    if (custom_zone->inside(sphere))
        return true;

    return false;
}

bool CCustomMonster::feel_touch_contact(IGameObject* O)
{
    const CSpaceRestrictor* const custom_zone = anomaly_of(O);
    if (!custom_zone)
        return true;

    Fsphere sphere;
    sphere.P = Position();
    sphere.R = 0.f;
    if (custom_zone->inside(sphere))
        return true;

    return false;
}

void CCustomMonster::load_killer_clsids(LPCSTR section)
{
    m_killer_clsids.clear();
    LPCSTR killers = pSettings->r_string(section, "killer_clsids");
    string16 temp;
    const u32 n = _GetItemCount(killers);
    m_killer_clsids.reserve(n);
    for (u32 i = 0; i < n; ++i)
        m_killer_clsids.push_back(TEXT2CLSID(_GetItem(killers, i, temp)));
}

bool CCustomMonster::is_special_killer(IGameObject* obj)
{
    return (
        obj && (std::find(m_killer_clsids.begin(), m_killer_clsids.end(), obj->GetClassId()) != m_killer_clsids.end()));
}

void CCustomMonster::feel_sound_new(IGameObject* who, int type, const CSound_UserDataPtr& user_data,
    const Fvector& position, float power)
{
    // Lain: added
    if (!g_Alive())
    {
        return;
    }
    if (getDestroy())
    {
        return;
    }
    memory().sound().feel_sound_new(who, type, user_data, position, power);
}

bool CCustomMonster::useful(const CItemManager* manager, const CGameObject* object) const
{
    return (memory().item().useful(object));
}

float CCustomMonster::evaluate(const CItemManager* manager, const CGameObject* object) const
{
    return (memory().item().evaluate(object));
}

bool CCustomMonster::useful(const CEnemyManager* manager, const CEntityAlive* object) const
{
    return (memory().enemy().useful(object));
}

float CCustomMonster::evaluate(const CEnemyManager* manager, const CEntityAlive* object) const
{
    return (memory().enemy().evaluate(object));
}

bool CCustomMonster::useful(const CDangerManager* manager, const CDangerObject& object) const
{
    return (memory().danger().useful(object));
}

float CCustomMonster::evaluate(const CDangerManager* manager, const CDangerObject& object) const
{
    return (memory().danger().evaluate(object));
}

CMovementManager* CCustomMonster::create_movement_manager() { return (xr_new<CMovementManager>(this)); }
CSound_UserDataVisitor* CCustomMonster::create_sound_visitor()
{
    return (m_sound_user_data_visitor = xr_new<CSound_UserDataVisitor>());
}

CMemoryManager* CCustomMonster::create_memory_manager() { return (xr_new<CMemoryManager>(this, create_sound_visitor())); }
const SRotation CCustomMonster::Orientation() const { return (movement().m_body.current); };
const MonsterSpace::SBoneRotation& CCustomMonster::head_orientation() const { return (movement().m_body); }
IFactoryObject* CCustomMonster::_construct()
{
    m_memory_manager = create_memory_manager();
    m_movement_manager = create_movement_manager();
    m_sound_player = xr_new<CSoundPlayer>(this);

    inherited::_construct();
    CScriptEntity::_construct();

    return (this);
}

void CCustomMonster::set_fov(float new_fov)
{
    VERIFY(new_fov > 0.f);
    eye_fov = new_fov;
}

void CCustomMonster::set_range(float new_range)
{
    VERIFY(new_range > 1.f);
    eye_range = new_range;
}

void CCustomMonster::on_restrictions_change()
{
    memory().on_restrictions_change();
    movement().on_restrictions_change();
}

LPCSTR CCustomMonster::visual_name(CSE_Abstract* server_entity) { return (inherited::visual_name(server_entity)); }
void CCustomMonster::on_enemy_change(const CEntityAlive* enemy) {}
CVisualMemoryManager* CCustomMonster::visual_memory() const { return (&memory().visual()); }
void CCustomMonster::save(NET_Packet& packet)
{
    inherited::save(packet);
    if (g_Alive())
        memory().save(packet);
}

void CCustomMonster::load(IReader& packet)
{
    inherited::load(packet);
    if (g_Alive())
        memory().load(packet);
}

bool CCustomMonster::update_critical_wounded(const u16& bone_id, const float& power)
{
    // object should not be critical wounded
    VERIFY(m_critical_wound_type == u32(-1));
    // check 'multiple updates during last hit' situation
    VERIFY(Device.dwTimeGlobal >= m_last_hit_time);

    if (m_critical_wound_threshold < 0)
        return false;

    float time_delta = m_last_hit_time ? float(Device.dwTimeGlobal - m_last_hit_time) / 1000.f : 0.f;
    m_critical_wound_accumulator += power - m_critical_wound_decrease_quant * time_delta;
    clamp(m_critical_wound_accumulator, 0.f, m_critical_wound_threshold);

    m_last_hit_time = Device.dwTimeGlobal;
    if (m_critical_wound_accumulator < m_critical_wound_threshold)
        return false;

    m_last_hit_time = 0;
    m_critical_wound_accumulator = 0.f;

    if (critical_wound_external_conditions_suitable())
    {
        BODY_PART::const_iterator I = m_bones_body_parts.find(bone_id);
        if (I == m_bones_body_parts.end())
            return false;

        m_critical_wound_type = (*I).second;

        critical_wounded_state_start();

        return true;
    }

    return false;
}

void CCustomMonster::spatial_move()
{
    inherited::spatial_move();

    get_moving_object()->on_object_move();
}

Fvector CCustomMonster::predict_position(const float& time_to_check) const
{
    return (movement().predict_position(time_to_check));
}

Fvector CCustomMonster::target_position() const { return (movement().target_position()); }
void CCustomMonster::create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation)
{
    const bool could = movement().enabled();
    inherited::create_anim_mov_ctrl(b, start_pose, local_animation);
    movement().enabled_changed(could);
}

void CCustomMonster::destroy_anim_mov_ctrl()
{
    const bool could = movement().enabled();
    inherited::destroy_anim_mov_ctrl();
    movement().enabled_changed(could);

    Fmatrix level = XFORM();
    for (Fvector* const axis : {&level.i, &level.j, &level.k})
        *axis = drive().to_level(*axis);
    float roll;
    level.getHPB(movement().m_body.current.yaw, movement().m_body.current.pitch, roll);

    movement().m_body.current.yaw *= -1.f;
    movement().m_body.current.pitch *= -1.f;

    movement().m_body.target.yaw = movement().m_body.current.yaw;
    movement().m_body.target.pitch = movement().m_body.current.pitch;

    m_pose.show(movement().m_body.current.yaw, movement().m_body.current.pitch);
}

void CCustomMonster::ForceTransform(const Fmatrix& m)
{
    character_physics_support()->ForceTransform(m);
    drive().placed();
}

Fvector CCustomMonster::spatial_sector_point()
{
    return inherited::spatial_sector_point().mad(drive().frame().up, Radius() * g_creatures->middle);
}

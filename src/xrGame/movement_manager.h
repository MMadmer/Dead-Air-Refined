////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai_monster_space.h"
#include "xrAICore/Navigation/graph_engine_space.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "Common/Noncopyable.hpp"
#include "Common/world/Mover.h"

class IGameObject;
class CSE_Abstract;

namespace MovementManager
{
enum EPathType : u32;
};

namespace DetailPathManager
{
enum EDetailPathType : u32;
};

template <typename _Graph, typename _VertexEvaluator, typename _vertex_id_type>
class CBaseLocationSelector;

template <typename _VertexEvaluator, typename _vertex_id_type, typename _index_type>
class CBaseGamePathManager;

template <typename _VertexEvaluator, typename _vertex_id_type, typename _index_type>
class CBaseLevelPathManager;

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SVertexType;

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SBaseParameters;

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SGameVertex;

class CEnemyLocationPredictor;
class CPatrolPathManager;
class CDetailPathManager;
class CPHMovementControl;
class CGameGraph;
class CLevelGraph;
class CRestrictedObject;
class CLocationManager;
class CCustomMonster;

namespace steering_behaviour
{
class manager;
}

namespace doors
{
class actor;
}

namespace DetailPathManager
{
struct STravelPathPoint;
};

class CLevelPathBuilder;
class CDetailPathBuilder;

class CMovementManager
{
private:
    friend class CLevelPathBuilder;
    friend class CDetailPathBuilder;

protected:
    using CBoneRotation = MonsterSpace::SBoneRotation;
    using EPathType = MovementManager::EPathType;
    using CTravelPathPoint = DetailPathManager::STravelPathPoint;
    using CBaseParameters = GraphEngineSpace::CBaseParameters;
    using CGameVertexParams = GraphEngineSpace::CGameVertexParams;

    using CGameLocationSelector = CBaseLocationSelector<CGameGraph, SGameVertex<float, u32, u32>, u32>;

    using CGamePathManager  = CBaseGamePathManager<SGameVertex<float, u32, u32>, u32, u32>;
    using CLevelPathManager = CBaseLevelPathManager<SBaseParameters<float, u32, u32>, u32, u32>;

private:
    enum EPathState
    {
        ePathStateSelectGameVertex = u32(0),
        ePathStateBuildGamePath,
        ePathStateContinueGamePath,

        ePathStateSelectPatrolPoint,

        ePathStateBuildLevelPath,
        ePathStateContinueLevelPath,

        ePathStateBuildDetailPath,

        ePathStatePathVerification,

        ePathStatePathCompleted,

        ePathStateTeleport,

        ePathStateDummy = u32(-1),
    };

protected:
    using NEAREST_OBJECTS = xr_vector<IGameObject*>;

protected:
    NEAREST_OBJECTS m_nearest_objects;

protected:
    float m_speed;

public:
    CBoneRotation m_body;

protected:
    bool m_path_actuality;

private:
    EPathState m_path_state;
    EPathType m_path_type;
    bool m_enabled;
    Fvector m_on_disable_object_position;
    float m_old_desirable_speed;
    bool m_extrapolate_path;
    bool m_build_at_once;
    bool m_wait_for_distributed_computation;

public:
    CGameVertexParams* m_base_game_selector;
    CBaseParameters* m_base_level_selector;
    CGameLocationSelector* m_game_location_selector;
    CGamePathManager* m_game_path_manager;
    CLevelPathManager* m_level_path_manager;
    CDetailPathManager* m_detail_path_manager;
    CPatrolPathManager* m_patrol_path_manager;
    CRestrictedObject* m_restricted_object;
    CLocationManager* m_location_manager;
    CLevelPathBuilder* m_level_path_builder;
    CDetailPathBuilder* m_detail_path_builder;
    CCustomMonster* m_object;

private:
    xr_unique_ptr<doors::actor> m_doors_actor; // of who opens doors
    MoverPatience m_patience;
    bool m_waits{};

private:
    void process_game_path();
    void process_level_path();
    void process_patrol_path();
    void apply_collision_hit(CPHMovementControl* movement_control);

protected:
    virtual void teleport(u32 game_vertex_id);

public:
    CMovementManager(CCustomMonster* object);
    virtual ~CMovementManager();
    virtual void Load(LPCSTR caSection);
    virtual void reinit();
    virtual void reload(LPCSTR caSection);
    virtual BOOL net_Spawn(CSE_Abstract* data);
    virtual void net_Destroy();
    virtual void on_frame(CPHMovementControl* movement_control, Fvector& dest_position);
    IC bool actual() const;
    bool actual_all() const;
    IC void set_path_type(EPathType path_type);
    void set_game_dest_vertex(const GameGraph::_GRAPH_ID& game_vertex_id);
    virtual void set_level_dest_vertex(u32 const& level_vertex_id);
    IC void set_build_path_at_once();
    void enable_movement(bool enabled);
    EPathType path_type() const;
    GameGraph::_GRAPH_ID game_dest_vertex_id() const;
    u32 level_dest_vertex_id() const;
    IC bool enabled() const;
    IC bool path_completed() const;
    IC const float& old_desirable_speed() const;
    IC void set_desirable_speed(float speed);
    const xr_vector<CTravelPathPoint>& path() const;
    IC void set_body_orientation(const MonsterSpace::SBoneRotation& orientation);
    IC const CBoneRotation& body_orientation() const;
    void update_path();
    // One frame of the way: by default a walk that stands before a door it has asked for and before a mover that would
    // cross the way sooner than it is past.
    virtual void move_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta);
    // From now on it has the doors on its way opened and shut.
    void open_doors();
    void on_death();
    const doors::actor* doors_actor() const { return m_doors_actor.get(); }
    // Whether it stood in the last frame for a door or a mover. Its desirable speed stays the one it came with.
    bool waits() const { return m_waits; }
    // Whether the way ahead, within this distance, leads a body this thick into a leaf of a mover that stands at this phase.
    bool is_going_into(const Mover& mover, float phase, float max_distance, float body) const;

    IC float speed() const;
    float speed(CPHMovementControl* movement_control) const;

    virtual void on_travel_point_change(const u32& previous_travel_point_index);
    virtual void on_build_path() {}
    template <typename T>
    IC bool accessible(T position_or_vertex_id, float radius = EPS_L) const;

    IC void extrapolate_path(bool value);
    IC bool extrapolate_path() const;

    bool distance_to_destination_greater(const float& distance_to_check) const;

    IC bool wait_for_distributed_computation() const;
    virtual bool can_use_distributed_computations(u32 option) const;

    void clear_path();

public:
    IC CGameVertexParams* base_game_params() const;
    IC CBaseParameters* base_level_params() const;
    IC CGameLocationSelector& game_selector() const;
    IC CGamePathManager& game_path() const;
    IC CLevelPathManager& level_path() const;
    IC CDetailPathManager& detail() const;
    IC CPatrolPathManager& patrol() const;
    IC CRestrictedObject& restrictions() const;
    IC CLocationManager& locations() const;
    IC CCustomMonster& object() const;
    IC CLevelPathBuilder& level_path_builder() const;
    IC CDetailPathBuilder& detail_path_builder() const;

public:
    virtual void on_restrictions_change();

protected:
    bool move_along_path() const;
    bool has_to_stand(float time_delta);
    void stand_on_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta);
    void walk_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta);

private:
    template <typename Visitor>
    bool look_along_path(float max_distance, const Visitor& visitor) const;
    bool waits_for_mover(float time_delta);

protected:
    Fvector path_position(const float& time_to_check);
    Fvector path_position(const float& velocity, const Fvector& position, const float& time_delta,
        u32& current_travel_point, float& dist, float& dist_to_target, Fvector& dir_to_target);

protected:
    virtual CRestrictedObject* create_restricted_object();
    xr_vector<u32>& level_path_path();

public:
    virtual void build_level_path();

private:
    void show_game_path_info();

public:
    virtual const float& prediction_speed() const;
    Fvector predict_position(const float& time_delta, const Fvector& position, u32& current_travel_point,
        const float& prediction_speed) const;
    Fvector predict_position(const float& time_delta) const;
    Fvector target_position() const;
};

#include "movement_manager_inline.h"

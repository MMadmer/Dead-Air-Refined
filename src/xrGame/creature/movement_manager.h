////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/ai_monster_space.h"
#include "xrAICore/Navigation/graph_engine_space.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "Common/Noncopyable.hpp"
#include "Common/world/Mover.h"
#include "xrNav/Crossing.h"
#include "xrNav/Profile.h"

#include <optional>
#include "base/abstract_location_selector.h"
#include "creature/game_path_manager.h"
#include "base/movement_manager_space.h"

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

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SVertexType;

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SGameVertex;

class CEnemyLocationPredictor;
class CGroundRoute;
class CPatrolPathManager;
class CDetailPathManager;
class CLevelPathManager;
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

namespace Nav
{
struct PathPoint;
struct Patience;
} // namespace Nav
class GroundDrive;

class CMovementManager
{
private:
    friend class CGroundRoute;

protected:
    using CBoneRotation = MonsterSpace::SBoneRotation;
    using EPathType = MovementManager::EPathType;
    using CTravelPathPoint = Nav::PathPoint;
    using CGameVertexParams = GraphEngineSpace::CGameVertexParams;

    using CGameLocationSelector = CBaseLocationSelector<CGameGraph, SGameVertex<float, u32, u32>, u32>;

    using CGamePathManager = CBaseGamePathManager<SGameVertex<float, u32, u32>, u32, u32>;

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
    float m_speed;

public:
    CBoneRotation m_body;

protected:
    bool m_path_actuality;

private:
    EPathState m_path_state;
    EPathType m_path_type;
    bool m_enabled; // as it has been told
    Fvector m_on_disable_object_position;
    float m_old_desirable_speed;
    bool m_extrapolate_path;
    bool m_build_at_once;

    Nav::Profile m_profile;
    std::optional<Nav::Crossing> m_crossing; // the link the body is led over
    float m_crossing_time{};

public:
    CGameVertexParams* m_base_game_selector;
    CGameLocationSelector* m_game_location_selector;
    CGamePathManager* m_game_path_manager;
    CLevelPathManager* m_level_path_manager;
    CDetailPathManager* m_detail_path_manager;
    CPatrolPathManager* m_patrol_path_manager;
    CRestrictedObject* m_restricted_object;
    CLocationManager* m_location_manager;
    CGroundRoute* m_route;
    CCustomMonster* m_object;

private:
    xr_unique_ptr<doors::actor> m_doors_actor; // of who opens doors
    MoverPatience m_patience;
    bool m_waits{};

private:
    void process_game_path();
    void process_level_path();
    void process_patrol_path();

    void begin_crossing();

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
    // One frame of the way by the drive: the place of the body then.
    Fvector on_frame(GroundDrive& drive, float time_delta);
    IC bool actual() const;
    bool actual_all() const;
    IC void set_path_type(EPathType path_type);
    void set_game_dest_vertex(const GameGraph::_GRAPH_ID& game_vertex_id);
    virtual void set_level_dest_vertex(u32 const& level_vertex_id);
    IC void set_build_path_at_once();
    void enable_movement(bool enabled);
    // Whoever changes what enabled() is made of tells it afterwards what it was before.
    void enabled_changed(bool could);
    EPathType path_type() const;
    GameGraph::_GRAPH_ID game_dest_vertex_id() const;
    u32 level_dest_vertex_id() const;
    // It goes by itself: it has not been told to stop, and no animation has the body.
    bool enabled() const;
    IC bool path_completed() const;
    IC const float& old_desirable_speed() const;
    IC void set_desirable_speed(float speed);
    const xr_vector<CTravelPathPoint>& path() const;
    IC void set_body_orientation(const MonsterSpace::SBoneRotation& orientation);
    IC const CBoneRotation& body_orientation() const;
    void update_path();
    // By default what a door or a mover stops stands before a door it has asked for and before a mover that would cross
    // the way sooner than it is past.
    virtual Fvector move_along_path(GroundDrive& drive, float time_delta);
    // From now on it has the doors on its way opened and shut.
    void open_doors();
    void on_death();
    // The body is carried by something else from here on: a new way begins where it is put down.
    void on_carried_away();
    const doors::actor* doors_actor() const { return m_doors_actor.get(); }
    // Whether it stood in the last frame for a door or a mover. Its desirable speed stays the one it came with.
    bool waits() const { return m_waits; }
    // Whether the way ahead, within this distance, leads a body this thick into a leaf of a mover that stands at this phase.
    bool is_going_into(const Mover& mover, float phase, float max_distance, float body) const;

    IC float speed() const;
    float speed(CPHMovementControl* movement_control) const;
    // For the drive: what the body has made of the frame.
    void set_speed(float speed) { m_speed = speed; }
    // For the drive: whether there is a line to follow.
    bool goes_along_path() const;

    // A link leads the body on, and the drive asks for each frame of it.
    bool crosses() const { return m_crossing.has_value(); }
    struct Crossed
    {
        Fvector place;
        Fvector velocity;
    };
    // Nothing: the body stays where it is.
    std::optional<Crossed> cross(float time_delta);

    virtual void on_travel_point_change(const u32& previous_travel_point_index);
    virtual void on_build_path() {}
    template <typename T>
    IC bool accessible(T position_or_vertex_id) const;

    IC void extrapolate_path(bool value);
    IC bool extrapolate_path() const;

    bool distance_to_destination_greater(const float& distance_to_check) const;

    virtual bool can_use_distributed_computations(u32 option) const;

    void clear_path();

public:
    IC CGameVertexParams* base_game_params() const;
    IC CGameLocationSelector& game_selector() const;
    IC CGamePathManager& game_path() const;
    IC CLevelPathManager& level_path() const;
    IC CDetailPathManager& detail() const;
    IC CPatrolPathManager& patrol() const;
    IC CRestrictedObject& restrictions() const;
    IC CLocationManager& locations() const;
    IC CCustomMonster& object() const;
    IC CGroundRoute& route() const;
    const Nav::Profile& profile() const { return m_profile; }
    // The line the creature walks by ends before its goal: a link leads on from there.
    bool link_ahead() const;

public:
    virtual void on_restrictions_change();

protected:
    // A way begins where the body stood as it stopped: of one that has been moved since it holds no more.
    void look_where_it_stands();
    bool has_to_stand(const GroundDrive& drive, float time_delta);
    Fvector stand_on_path(GroundDrive& drive, float time_delta);

private:
    template <typename Visitor>
    bool look_along_path(float max_distance, const Visitor& visitor) const;
    bool waits_for_mover(float time_delta);

protected:
    virtual CRestrictedObject* create_restricted_object();
    virtual Nav::Patience patience() const;

public:
    // Asked for by the route on the thread that finds the way. False: there is more to do, and it is asked for in the next
    // frame again, with `begins` off.
    virtual bool find_way(CGroundRoute& route, bool begins);

private:
    void show_game_path_info();

public:
    virtual const float& prediction_speed() const;
    Fvector predict_position(const float& time_delta) const;
    Fvector target_position() const;
};

#include "creature/movement_manager_inline.h"

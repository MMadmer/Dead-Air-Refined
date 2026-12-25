////////////////////////////////////////////////////////////////////////////
//	Module 		: detailed_path_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Detail path manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "level/restricted_object.h"
#include "base/detail_path_manager_space.h"
#include "creature/movement_manager.h"
#include "object/PHMovementControl.h"

class CGameObject;

using namespace DetailPathManager;

// The line a creature walks by, how far along it is, and what it wants of the next one (CDetailPathBuilder draws it).
class CDetailPathManager : protected SDetailPathWish, protected SDetailPathShape
{
public:
    using STravelParams = DetailPathManager::STravelParams;
    using STravelPoint = DetailPathManager::STravelPoint;
    using VELOCITIES = SDetailPathWish::VELOCITIES;

private:
    CRestrictedObject* m_restricted_object;

protected:
    u32 m_current_travel_point;

private:
    bool m_actuality;
    EDetailPathType m_path_type;
    u32 m_time_path_built;
    float m_distance_to_target;
    bool m_distance_to_target_actual;

private:
    void update_distance_to_target();
    IC void keep_actual_if(bool same);

    friend class CScriptEntity;
    friend class CMovementManager;
#ifdef DEBUG
    friend class CLevelGraph;
    friend class CCustomMonster;
#endif

public:
    CDetailPathManager(CRestrictedObject* object);
    virtual ~CDetailPathManager();
    virtual void reinit();

    const SDetailPathWish& wish() const { return *this; }
    // Takes a drawn line and leaves the one it had. `keep_walking`: only what it says of itself is taken, the creature
    // goes on by the line it has. `wanted`: nothing has changed in the wish since it was drawn.
    void adopt(SDetailPathShape& shape, bool keep_walking, bool wanted);
    // The line of who is led over a link: straight there from where the last one ended.
    void lead_to(const Fvector& position, u32 vertex_id);

    Fvector direction() const;
    bool try_get_direction(Fvector& direction) const;
    IC bool actual() const;
    IC void make_inactual();
    IC bool failed() const;
    IC bool completed(const Fvector& position, bool bRealCompleted, const u32& travel_point_point_index) const;
    IC bool completed(const Fvector& position, bool bRealCompleted = true) const;
    IC u32 curr_travel_point_index() const;
    // For the drive of the body: the last point of the line the body has passed.
    u32& passed_point() { return m_current_travel_point; }

public:
    IC const xr_vector<STravelPathPoint>& path() const;
    IC xr_vector<STravelPathPoint>& path();
    IC const STravelPathPoint& curr_travel_point() const;
    IC const Fvector& dest_position() const;
    IC const Fvector& dest_direction() const;
    IC const u32 velocity_mask() const;
    IC const u32 desirable_mask() const;
    IC const bool try_min_time() const;
    IC const bool use_dest_orientation() const;
    IC const u32 time_path_built() const;
    using SDetailPathWish::velocity;
    IC const VELOCITIES& velocities() const;
    IC void add_velocity(const u32& velocity_id, const STravelParams& params);
    IC void set_dest_position(const Fvector& dest_position);
    IC void set_dest_direction(const Fvector& dest_direction);
    IC void set_path_type(const EDetailPathType path_type);
    IC void set_velocity_mask(const u32 mask);
    IC void set_desirable_mask(const u32 mask);
    IC void set_try_min_time(const bool try_min_time);
    IC void set_use_dest_orientation(const bool use_dest_orientation);
    IC void set_state_patrol_path(const bool state_patrol_path);
    IC bool state_patrol_path() const;
    IC void extrapolate_length(float extrapolate_length);
    IC float extrapolate_length() const;

public:
    void on_travel_point_change(const u32& previous_travel_point_index);
    IC const float& distance_to_target();
    u32 location_on_path(const CGameObject* object, float distance, Fvector& result) const;
    IC const u32& dest_vertex_id() const;
    IC const u32& last_patrol_point() const;
};

#include "creature/detail_path_manager_inline.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_obstacles.h
//	Created 	: 27.12.2003
//	Modified	: 13.02.2008
//	Author		: Dmitriy Iassenev
//	Description : stalker movement manager class with obstacles avoiding
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/dynamic_obstacles_avoider.h"
#include "object/obstacles_query.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/static_obstacles_avoider.h"

class CAI_Stalker;
class CGroundRoute;
class CRestrictedObject;
class GroundDrive;

#ifndef STALKER_MOVEMENT_MANAGER_OBSTACLES_H_INCLUDED
#define STALKER_MOVEMENT_MANAGER_OBSTACLES_H_INCLUDED

#include "creature/stalker_movement_manager_base.h"
#include "creature/static_obstacles_avoider.h"
#include "creature/dynamic_obstacles_avoider.h"

class CRestrictedObjectObstacle;

class stalker_movement_manager_obstacles : public stalker_movement_manager_base
{
private:
    using inherited = stalker_movement_manager_base;

public:
    stalker_movement_manager_obstacles(CAI_Stalker* object);
    Fvector move_along_path(GroundDrive& drive, float time_delta) override;

private:
    using AREA = obstacles_query::AREA;

private:
    virtual CRestrictedObject* create_restricted_object() override;

public:
    IC CRestrictedObjectObstacle& restricted_object() const;

private:
    IC void remove_query_objects(const Fvector& position, const float& radius);
    bool apply_border(const obstacles_query& query);
    void remove_border(const obstacles_query& query);
    void rebuild_path();
    Fvector move_past_obstacles(GroundDrive& drive, float time_delta);

public:
    bool can_build_restricted_path(const obstacles_query& query);

private:
    bool goes_by_the_way_to(u32 dest_vertex_id) const;
    void begin_way(CGroundRoute& route);
    void keep_old(CGroundRoute& route);
    bool simulate_path_navigation(CGroundRoute& route);

protected:
    Nav::Patience patience() const override;

public:
    bool find_way(CGroundRoute& route, bool begins) override;
    virtual const float& prediction_speed() const override;

private:
    // What the way that is being found has to be.
    enum class EWay : u8
    {
        PastObstacles,
        Straight, // as if nothing stood there, for none leads past them
        Any, // there is a straight one: past them if it can be, else that one
    };
    EWay m_way_wanted{};
    bool m_old_way_leads_there; // it is worth going on by
    obstacles_query m_saved_current_iteration;

private:
    CRestrictedObjectObstacle* m_restricted_object;
    static_obstacles_avoider m_static_obstacles;
    dynamic_obstacles_avoider m_dynamic_obstacles;
    u32 m_last_dest_vertex_id;
    u32 m_last_fail_time;
    xr_vector<u32> m_temp_path;
    bool m_failed_to_build_path;
}; // class stalker_movement_manager_obstacles

#include "creature/stalker_movement_manager_obstacles_inline.h"

#endif // #ifndef STALKER_MOVEMENT_MANAGER_OBSTACLES_H_INCLUDED

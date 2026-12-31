////////////////////////////////////////////////////////////////////////////
//	Module 		: sight_action.h
//	Created 	: 27.12.2003
//  Modified 	: 03.04.2004
//	Author		: Dmitriy Iassenev
//	Description : Sight action
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/sight_manager_space.h"
#include "creature/control_action.h"
#include "xrEngine/ObjectRef.h"

class CAI_Stalker;
class CGameObject;

class CSightAction : public CControlAction
{
public:
    using ESightType = SightManager::ESightType;

protected:
    ESightType m_sight_type;
    bool m_torso_look{};
    bool m_path{};
    bool m_no_pitch{};
    Fvector m_vector3d{};
    ObjectRef<const CGameObject> m_object_to_look;
    u32 m_start_time{};

protected:
    u32 m_time{};
    u32 m_internal_state{ u32(-1) };
    u32 m_start_state_time{};
    u32 m_stop_state_time{};
    float m_cover_yaw{};

protected:
    Fvector m_holder_start_position{};
    Fvector m_object_start_position{};
    u32 m_state_fire_object{}; // 0 : standard object navigation, 1 : vis_point navigation
    u32 m_state_fire_switch_time{};
    bool m_already_switched{};
    bool m_initialized{};

private:
    IC void aim_at_fire_position();
    void predict_object_position(bool use_exact_position);

protected:
    void execute_current_direction();
    void execute_path_direction();
    void execute_direction();
    void execute_position(Fvector const& look_position);
    void execute_object();
    void execute_cover();
    void execute_search();
    void initialize_cover_look_over();
    void execute_cover_look_over();
    void initialize_fire_object();
    void execute_fire_object();
    void execute_animation_direction();

public:
    IC CSightAction();
    IC CSightAction(const ESightType& sight_type, bool torso_look = false, bool path = false);
    IC CSightAction(const ESightType& sight_type, const Fvector& vector3d, bool torso_look = false);
    IC CSightAction(const ESightType& sight_type, const Fvector* vector3d);
    CSightAction(
        const CGameObject* object_to_look, bool torso_look = false, bool fire_object = false, bool no_pitch = false);
    void initialize();
    void execute();
    void finalize();
    void on_frame();
    IC void set_vector3d(const Fvector& position);
    IC bool operator==(const CSightAction& sight_action) const;
    // A direction without a length and a place that is no number say nothing of where to look.
    IC bool says_where() const;
    // An object that is gone leaves the look where it was.
    void forget_lost();
    bool change_body_speed() const;
    float body_speed() const;
    bool change_head_speed() const;
    float head_speed() const;
    IC ESightType sight_type() const;
    IC const CGameObject* object_to_look() const;
    IC const Fvector& vector3d() const;
    bool target_reached();
    IC u32 const& state_fire_object() const;
};

#include "creature/sight_action_inline.h"

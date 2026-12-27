////////////////////////////////////////////////////////////////////////////
//	Module 		: sight_manager.h
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Sight manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/person_arms.h"
#include "creature/setup_manager.h"
#include "creature/sight_control_action.h"

class CGameObject;
class CSightAction;
struct GlanceRules;
struct StalkerBones;

namespace LevelGraph
{
class CLevelVertex;
};

class CAI_Stalker;

class CSightManager : public CSetupManager<CSightControlAction, CAI_Stalker, u32>
{
public:
    using inherited = CSetupManager<CSightControlAction, CAI_Stalker, u32>;

public:
    enum aiming_type
    {
        aiming_none = u32(0),
        aiming_weapon = u32(1),
        aiming_head = u32(2),
    }; // enum
    enum animation_frame_type
    {
        animation_frame_none = u32(0),
        animation_frame_start = u32(1),
        animation_frame_end = u32(2),
    }; // enum

private:
    struct bone_parameters_base
    {
        Fmatrix m_rotation{Fidentity};
    }; // struct bone_parameters_base

    struct bone_parameters : bone_parameters_base
    {
        float m_factor;
    }; // struct bone_parameters

    struct parameters
    {
        bone_parameters m_spine;
        bone_parameters m_shoulder;
        bone_parameters m_head;
    }; // struct parameters

    struct parameters_base
    {
        bone_parameters_base m_spine;
        bone_parameters_base m_shoulder;
        bone_parameters_base m_head;
    }; // struct parameters

private:
    parameters m_current;
    parameters_base m_target;
    shared_str m_animation_id;
    aiming_type m_aiming_type{ aiming_none };
    animation_frame_type m_animation_frame;

private:
    const struct StalkerBones* m_bones{};
    float m_max_left_angle;
    float m_max_right_angle;
    bool m_enabled{ true };
    bool m_turning_in_place{};

    PersonArms m_arms;
    u32 m_face_until{}; // the whole body is turned to what he looks at
    float m_look{}; // the heading of the look the bones show, from the body
    barrel::Angles m_lead; // of the head before the turns of the sight

    // A look aside on top of the turns of the sight, whatever holds the sight.
    const GlanceRules* m_glance_rules{};
    u32 m_glance_until{}; // 0: until it is ended
    u16 m_glance_object{u16(-1)};
    float m_glance_yaw{};
    float m_glance_pitch{};

private:
    bool aim_target(Fvector& my_position, Fvector& aim_target, const CGameObject* object) const;
    void process_action(float const time_delta);
    void lead_with_head(float time_delta);
    // Of the head against the body, as the sight turns it.
    Fvector head_angles() const;
    // Where the glance would turn it on top of that: yaw and pitch, both 0 when there is none.
    Fvector2 glance_angles();

public:
    CSightManager(CAI_Stalker* object);
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    void forget_lost();
    void Exec_Look(float dt);
    void SetPointLookAngles(const Fvector& tPosition, float& yaw, float& pitch, Fvector const& look_position,
        const CGameObject* object = 0);
    void SetFirePointLookAngles(const Fvector& tPosition, float& yaw, float& pitch, Fvector const& look_position,
        const CGameObject* object = 0);
    void SetDirectionLook();
    void SetLessCoverLook(const LevelGraph::CLevelVertex* tpNode, bool bDifferenceLook);
    void SetLessCoverLook(const LevelGraph::CLevelVertex* tpNode, float fMaxHeadTurnAngle, bool bDifferenceLook);
    void vfValidateAngleDependency(float x1, float& x2, float x3);
    IC bool GetDirectionAnglesByPrevPositions(float& yaw, float& pitch);
    bool GetDirectionAngles(float& yaw, float& pitch);
    IC bool use_torso_look() const;
    template <typename T1, typename T2, typename T3>
    IC void setup(T1 _1, T2 _2, T3 _3);
    template <typename T1, typename T2>
    IC void setup(T1 _1, T2 _2);
    template <typename T1>
    IC void setup(T1 _1);
    void setup(const CSightAction& sight_action);
    virtual void update();
    IC bool enabled() const;
    void enable(bool value);
    // Turns the whole body, not the chest alone, to what he looks at; asked anew as long as it is needed.
    void face();
    [[nodiscard]] const PersonArms& arms() const { return m_arms; }
    void struck(float force) { m_arms.struck(force); }

    // Turns the head to an object for so many milliseconds, for good with 0; u16(-1) ends it.
    void glance(u16 object, u32 ms);
    void update_glance(float time_delta);
    [[nodiscard]] bool glancing() const { return m_glance_yaw != 0.f || m_glance_pitch != 0.f; }
    // Adds the glance to the turns of the spine, the shoulders and the head.
    void add_glance(Fmatrix (&turns)[3]) const;

private:
    void adjust_orientation();
    void slerp_rotations(float time_delta, float angular_speed);
    void compute_aiming(float time_delta, float angular_speed);

public:
    Fvector aiming_position() const;
    Fvector object_position() const;

public:
    IC Fmatrix const& current_spine_rotation() const;
    IC Fmatrix const& current_shoulder_rotation() const;
    IC Fmatrix const& current_head_rotation() const;

public:
    IC void bone_aiming();
    IC void bone_aiming(
        shared_str const& animation_id, animation_frame_type const animation_frame, aiming_type const aiming_type);
};

#include "creature/sight_manager_inline.h"

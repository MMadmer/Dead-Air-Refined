#pragma once
#include "step_manager_defs.h"

#include "xrCore/Animation/Blends.h"
#include "xrEngine/Feel_Touch.h"

class CEntityAlive;
struct SurfaceContact;
class CStepManager
{
    u8 m_legs_count;

    STEPS_MAP m_steps_map;
    SStepInfo m_step_info;

    CEntityAlive* m_object;

    u16 m_foot_bones[MAX_LEGS_COUNT];
    BlendRef m_blend;

    u32 m_time_anim_started;

public:
    CStepManager();
    virtual ~CStepManager();

    // init on construction
    virtual IFactoryObject* _construct();
    virtual void reload(LPCSTR section);

    // call on set animation
    void on_animation_start(MotionID motion_id, const BlendRef& blend);
    // call on updateCL
    void update(bool b_hud_view);

    // process event
    virtual void event_on_step() {}
protected:
    Fvector get_foot_position(ELegType leg_type);
    virtual bool is_on_ground() { return true; }
private:
    // What the foot came down on.
    SurfaceContact foot_contact(ELegType leg, float power, bool own);
    void reload_foot_bones();
    void load_foot_bones(CInifile::Sect& data);

    float get_blend_time();
};

#pragma once
#include "player/step_manager_defs.h"

#include "xrCore/Animation/Blends.h"

class CEntityAlive;
struct SurfaceContact;
namespace gait
{
struct Gait;
struct Leg;
}

class CStepManager
{
    u8 m_legs_count{};

    STEPS_MAP m_steps_map;

    CEntityAlive* m_object;

    u16 m_foot_bones[MAX_LEGS_COUNT];
    BlendRef m_blend;

    StepClock m_clock;
    bool m_waits_for_gait{}; // the feet of the clip are being measured yet

public:
    CStepManager();
    virtual ~CStepManager();

    // init on construction
    virtual IFactoryObject* _construct();
    virtual void reload(LPCSTR section);

    // call on set animation
    // A motion that step_params do not name is told by its own feet, unless it is asked not to be.
    void on_animation_start(MotionID motion_id, const BlendRef& blend, bool by_feet = true);
    // call on updateCL
    void update(bool b_hud_view);

    // process event
    virtual void event_on_step() {}
    // A foot has come down there; no clip had it.
    void StepAt(const Fvector& point, float power, bool own);
protected:
    Fvector get_foot_position(ELegType leg_type);
    virtual bool is_on_ground() { return true; }
private:
    // What the foot came down on.
    SurfaceContact foot_contact(const Fvector& foot, float power, bool own);
    void reload_foot_bones();
    void load_foot_bones(CInifile::Sect& data);

    void begin_by(const SStepParam& params);
    void begin_by(const gait::Gait& gait);
    void ask_gait();
    std::optional<u32> leg_of(const gait::Leg& leg) const;
};

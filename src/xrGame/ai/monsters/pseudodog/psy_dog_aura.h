#pragma once
////////////////////////////////////////////////////////////////////////
// Effector controlling class
////////////////////////////////////////////////////////////////////////
#include "pp_effector_custom.h"
#include "xrEngine/ObjectRef.h"

class CPPEffectorPsyDogAura : public CPPEffectorCustom
{
    using inherited = CPPEffectorCustom;

    enum
    {
        eStateFadeIn,
        eStateFadeOut,
        eStatePermanent
    } m_effector_state;

    u32 m_time_state_started;
    u32 m_time_to_fade;

public:
    CPPEffectorPsyDogAura(const SPPInfo& ppi, u32 time_to_fade);
    bool update() override;
    void switch_off();
};

class CPsyDog;
class CActor;

class CPsyDogAura : public CPPEffectorCustomController<CPPEffectorPsyDogAura>
{
    CPsyDog* m_object;
    ObjectRef<CActor> m_actor;

    u32 m_time_actor_saw_phantom;
    u32 m_time_phantom_saw_actor;

public:
    CPsyDogAura(CPsyDog* dog) : m_object(dog) {}
    void reinit();
    void on_death();
    void update_schedule();
};

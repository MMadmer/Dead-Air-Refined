#pragma once
#include "PHSimpleCharacter.h"
class CPHAICharacter : public CPHSimpleCharacter
{
    using inherited = CPHSimpleCharacter;

    bool m_forced_physics_control;

public:
    CPHAICharacter();
    CPHAICharacter* CastAICharacter() override { return this; }
    void ValidateWalkOn() override;
    bool TryPosition(Fvector pos, bool exact_state) override;
    void Jump(const Fvector& jump_velocity) override;
    void SetMaximumVelocity(dReal vel) override { m_max_velocity = vel; }
    void InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2) override;
    void SetForcedPhysicsControl(bool v) override { m_forced_physics_control = v; }
    bool ForcedPhysicsControl() override { return m_forced_physics_control; }
    void Create(const Fvector& sizes) override;

private:
    void UpdateStaticDamage(dContact* c, SGameMtl* tri_material, bool bo1) override {}
#ifdef DEBUG
    void OnRender() override;
#endif
};

#pragma once
#include "PHSimpleCharacter.h"
class CPHAICharacter : public CPHSimpleCharacter
{
    using inherited = CPHSimpleCharacter;

    bool m_forced_physics_control;

public:
    CPHAICharacter();
    CPHAICharacter* CastAICharacter() override { return this; }
    // virtual		void		SetPosition							(const Fvector &pos);
    // virtual		void		SetDesiredPosition					(const Fvector& pos)
    // {m_vDesiredPosition.set(pos)
    // ;}
    // virtual		void		GetDesiredPosition					(Fvector& dpos)
    // {dpos.set(m_vDesiredPosition)
    // ;}
    void ValidateWalkOn() override;
    //	virtual		void		BringToDesired						(float time,float velocity,float force=1.f)
    //;
    bool TryPosition(Fvector pos, bool exact_state) override;
    void Jump(const Fvector& jump_velocity) override;
    void SetMaximumVelocity(dReal vel) override { m_max_velocity = vel; }
    void InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2) override;
    void SetForcedPhysicsControl(bool v) override { m_forced_physics_control = v; }
    bool ForcedPhysicsControl() override { return m_forced_physics_control; }
    void Create(dVector3 sizes) override;

private:
    void UpdateStaticDamage(dContact* c, SGameMtl* tri_material, bool bo1) override {}
// virtual		EEnvironment CheckInvironment					();
#ifdef DEBUG
    void OnRender() override;
#endif
};

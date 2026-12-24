#pragma once

#include "PhysicsShell.h"
#include "PhysicsShellAnimatorBoneData.h"
#include "PHUpdateObject.h"

class CPHShell;

// Leads the bodies of a shell by the animation of its model. The animation is read once a frame and gone through step by
// step, so that the velocity of the bodies is the one of the animation; a shell whose animation stands is left to sleep.
class CPhysicsShellAnimator final : public CPHUpdateObject
{
    xr_vector<CPhysicsShellAnimatorBoneData> m_bones_data;
    CPHShell* m_pPhysicsShell;
    Fmatrix m_StartXFORM;
    float m_ahead{}; // seconds from where the bodies are held to the targets
    bool m_callbacks_reset{};

    void CreateJoints(LPCSTR controled);
    void CreateJoint(CPHElement* e);

public:
    CPhysicsShellAnimator(CPHShell* _pPhysicsShell, CInifile const* ini, LPCSTR section);
    ~CPhysicsShellAnimator() override;
    void OnFrame();
    void PhTune(float step) override;
    void PhDataUpdate(float) override {}
};

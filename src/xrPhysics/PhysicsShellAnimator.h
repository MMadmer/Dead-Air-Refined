#pragma once

#include "PhysicsShell.h"
#include "PhysicsShellAnimatorBoneData.h"
class CPHShell;
class CPhysicsShellAnimator
{
    friend class CPhysicsShellAnimatorBoneData;
    xr_vector<CPhysicsShellAnimatorBoneData> m_bones_data;
    CPHShell* m_pPhysicsShell;
    Fmatrix m_StartXFORM;
    bool m_callbacks_reset{};

    void CreateJoints(LPCSTR controled);
    void CreateJoint(CPHElement* e);

public:
    CPhysicsShellAnimator(CPHShell* _pPhysicsShell, CInifile const* ini, LPCSTR section);
    ~CPhysicsShellAnimator();
    void OnFrame();
};

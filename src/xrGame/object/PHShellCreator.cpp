#include "StdAfx.h"
#include "object/PHShellCreator.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/things_air.h"
#include "Include/xrRender/Kinematics.h"

void CPHShellSimpleCreator::CreatePhysicsShell()
{
    CPhysicsShellHolder* owner = smart_cast<CPhysicsShellHolder*>(this);
    VERIFY(owner);
    if (!owner->Visual())
        return;

    IKinematics* pKinematics = smart_cast<IKinematics*>(owner->Visual());
    VERIFY(pKinematics);

    if (owner->PPhysicsShell())
        return;

    phys_shell_verify_object_model(*owner);

    owner->PPhysicsShell() = P_create_Shell();
    owner->m_pPhysicsShell->build_FromKinematics(pKinematics, nullptr);

    owner->PPhysicsShell()->set_PhysicsRefObject(owner);
    owner->PPhysicsShell()->mXFORM.set(owner->XFORM());
    owner->PPhysicsShell()->SetAirResistance(g_things_air->air.x, g_things_air->air.y);
}

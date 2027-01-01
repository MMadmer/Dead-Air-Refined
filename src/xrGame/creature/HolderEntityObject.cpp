#include "StdAfx.h"

#include "creature/HolderEntityObject.h"

#include "Include/xrRender/Kinematics.h"

#include "xrPhysics/PhysicsShell.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
struct HolderSeat
{
    shared_str camera;

    void Read(const Tuning::Section& in) { in(camera, "camera"); }
};
const Tuning::Table<HolderSeat> g_holder_seat{"engine_holder_seat"};
} // namespace

CHolderEntityObject::CHolderEntityObject() : SeatHost(*part<Parts::Seats>()) {}

bool CHolderEntityObject::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    xr_vector<u16> fixed_bones;
    fixed_bones.push_back(K->LL_GetBoneRoot());
    PPhysicsShell() = P_build_Shell(this, false, fixed_bones);

    processing_activate();
    setVisible(true);
    setEnabled(true);
    return true;
}

void CHolderEntityObject::net_Destroy()
{
    inherited::net_Destroy();
    processing_deactivate();
}

void CHolderEntityObject::Hit(SHit* pHDS)
{
    if (!engaged())
        inherited::Hit(pHDS);
}

void CHolderEntityObject::describe_seat(SeatDef& seat, u16 /*index*/) const
{
    seat.cameras[SeatDef::First] = g_holder_seat->camera;
}

void CHolderEntityObject::seat_taken(Seat& seat)
{
    SeatHost::seat_taken(seat);
    m_pPhysicsShell->EnabledCallbacks(false);
}

void CHolderEntityObject::seat_left(Seat& seat, CEntityAlive& who)
{
    SeatHost::seat_left(seat, who);
    if (!engaged())
        m_pPhysicsShell->EnabledCallbacks(true);
}

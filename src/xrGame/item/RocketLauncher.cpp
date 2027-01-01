//////////////////////////////////////////////////////////////////////
// RocketLauncher.cpp:	интерфейс для семейства объектов
//						стреляющих гранатами и ракетами
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/RocketLauncher.h"
#include "item/ExplosiveRocket.h"
#include "object/Level.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/MathUtils.h"
#include "xrEngine/IGame_Persistent.h"
#include "base/combat/WeaponMount.h"
#include "item/CustomRocket.h"
#include "item/Explosive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "base/xrServer_Space.h"
#include "xrCore/Tuning.h"

namespace
{
struct LauncherAim
{
    float aims_within; // metres

    void Read(const Tuning::Section& in) { in(aims_within, "aims_within", 1.f); }
};
const Tuning::Table<LauncherAim> g_launcher_aim{"engine_rocket"};
} // namespace

CRocketLauncher::CRocketLauncher()
{
}
CRocketLauncher::~CRocketLauncher() {}
void CRocketLauncher::Load(LPCSTR section) { m_fLaunchSpeed = pSettings->r_float(section, "launch_speed"); }
void CRocketLauncher::SpawnRocket(const shared_str& rocket_section, CGameObject* parent_rocket_launcher)
{
    R_ASSERT3(rocket_section.size(), "What a launcher is loaded with names no rocket",
        parent_rocket_launcher->cNameSect().c_str());
    CSE_Abstract* D = F_entity_Create(rocket_section.c_str());
    R_ASSERT(D);
    CSE_Temporary* l_tpTemporary = smart_cast<CSE_Temporary*>(D);
    R_ASSERT(l_tpTemporary);
    l_tpTemporary->m_tNodeID = parent_rocket_launcher->ai_location().level_vertex_id();
    D->s_name = rocket_section;
    D->set_name_replace("");

    D->s_RP = 0xff;
    D->ID = 0xffff;
    D->ID_Parent = parent_rocket_launcher->ID();
    D->ID_Phantom = 0xffff;
    D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    D->RespawnTime = 0;

    NET_Packet P;
    D->Spawn_Write(P, TRUE);
    Level().Send(P);
    F_entity_Destroy(D);
}

void CRocketLauncher::AttachRocket(u16 rocket_id, CGameObject* parent_rocket_launcher)
{
    CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(rocket_id));
    CCustomRocket* pRocket = smart_cast<CCustomRocket*>(object);
    // A script may spawn into a parent id it kept from before: the id now names a launcher and the item is no rocket.
    if (!pRocket)
    {
        Msg("! [launcher] %s was given an object that is no rocket: %s", parent_rocket_launcher->cName().c_str(),
            object ? object->cName().c_str() : "(gone)");
        if (object)
            object->DestroyObject();
        return;
    }

    pRocket->m_pOwner = smart_cast<CGameObject*>(parent_rocket_launcher->H_Root());
    VERIFY(pRocket->m_pOwner);
    pRocket->H_SetParent(parent_rocket_launcher);
    m_rockets.push_back(pRocket);
}

void CRocketLauncher::DetachRocket(u16 rocket_id, bool bLaunch)
{
    CCustomRocket* pRocket = smart_cast<CCustomRocket*>(Level().Objects.net_Find(rocket_id));

    VERIFY(pRocket);
    auto It = std::find(m_rockets.begin(), m_rockets.end(), pRocket);
    auto It_l = std::find(m_launched_rockets.begin(), m_launched_rockets.end(), pRocket);

    VERIFY((It != m_rockets.end()) || (It_l != m_launched_rockets.end()));;

    if (It != m_rockets.end())
    {
        (*It)->m_bLaunched = bLaunch;
        (*It)->H_SetParent(nullptr);
        m_rockets.erase(It);
    };

    if (It_l != m_launched_rockets.end())
    {
        (*It_l)->m_bLaunched = bLaunch;
        (*It_l)->H_SetParent(nullptr);
        m_launched_rockets.erase(It_l);
    }
}

void CRocketLauncher::LaunchRocket(const CGameObject& launcher, const combat::Line& line, const u16 initiator)
{
    CCustomRocket* rocket = getCurrentRocket();
    VERIFY(rocket);

    Fmatrix start{Fidentity};
    start.k.normalize(line.direction);
    Fvector::generate_orthonormal_basis(start.k, start.j, start.i);
    start.c = line.position;
    VERIFY2(_valid(start), "CRocketLauncher::LaunchRocket. Invalid line of fire!");
    rocket->SetLaunchParams(start, Fvector().mul(start.k, m_fLaunchSpeed), zero_vel);
    m_launched_rockets.push_back(rocket);

    if (CExplosiveRocket* explosive = smart_cast<CExplosiveRocket*>(rocket))
        explosive->SetInitiator(initiator);

    Level().Post({ GE_LAUNCH_ROCKET, launcher.ID(), GameEvent::Release{ rocket->ID() } });
}

Fvector CRocketLauncher::LobbedDirection(const combat::Line& line) const
{
    collide::rq_result target;
    if (!Level().ObjectSpace.RayPick(
            line.position, line.direction, g_launcher_aim->aims_within, collide::rqtStatic, target, nullptr))
        return line.direction;

    Fvector ways[2];
    const Fvector way = Fvector().mul(line.direction, target.range);
    const float gravity = physics_world()->Gravity();
    return TransferenceAndThrowVelToThrowDir(way, m_fLaunchSpeed, gravity, ways) ? ways[0] : line.direction;
}

CCustomRocket* CRocketLauncher::getCurrentRocket()
{
    if (m_rockets.size())
        return m_rockets.back();
    return (CCustomRocket*)nullptr;
}

void CRocketLauncher::dropCurrentRocket() { m_rockets.pop_back(); }
u32 CRocketLauncher::getRocketCount() { return u32(m_rockets.size()); }

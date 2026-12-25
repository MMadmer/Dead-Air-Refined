#pragma once

#include "combat/WeaponMount.h"
#include "xrEngine/Feel_Touch.h"

class CCustomRocket;
class CGameObject;

class CRocketLauncher
{
public:
    CRocketLauncher();
    ~CRocketLauncher();

    virtual void Load(LPCSTR section);

    void AttachRocket(u16 rocket_id, CGameObject* parent_rocket_launcher);
    void DetachRocket(u16 rocket_id, bool bLaunch);

    void SpawnRocket(const shared_str& rocket_section, CGameObject* parent_rocket_launcher);

protected:
    // The current rocket leaves `launcher`, which holds it, along `line`; `initiator` answers for what it does.
    void LaunchRocket(const CGameObject& launcher, const combat::Line& line, u16 initiator);
    // The way up from the line that throws a rocket into the place the line meets; the line's own when there is none.
    Fvector LobbedDirection(const combat::Line& line) const;

    using ROCKET_VECTOR = xr_vector<CCustomRocket*>;
    ROCKET_VECTOR m_rockets;
    ROCKET_VECTOR m_launched_rockets;

    CCustomRocket* getCurrentRocket();
    void dropCurrentRocket();
    u32 getRocketCount();
    float m_fLaunchSpeed;
};

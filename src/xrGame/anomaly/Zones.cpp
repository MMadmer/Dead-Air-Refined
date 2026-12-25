// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "anomaly/Zones.h"

#include "xrServer_Objects_ALife_Monsters.h"

#include "Include/xrRender/KinematicsAnimated.h"
#include "anomaly/Show.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_Abstract.h"

CTorridZone::CTorridZone() : CCustomZone(anomaly::Force::burst) { m_show.set_wandering(); }

bool CTorridZone::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;
    CSE_ALifeTorridZone* said = smart_cast<CSE_ALifeTorridZone*>(DC);
    VERIFY(said);
    m_path.Load(said->get_motion());
    m_path.Play(true);
    return true;
}

// Far off it moves by leaps, and a light would show them.
anomaly::Living CTorridZone::living() const
{
    anomaly::Living living = inherited::living();
    if (!near_camera())
        living.lights = {};
    return living;
}

void CTorridZone::wander(u32 dt)
{
    m_path.Update(float(dt) * 0.001f);
    XFORM().set(m_path.XFORM());
}

// Its way is begun anew.
void CTorridZone::turned(bool on)
{
    if (on)
        m_path.Play(true);
    else
        m_path.Stop();
}

bool CVisualZone::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    const CSE_ALifeZoneVisual* said = smart_cast<CSE_ALifeZoneVisual*>(DC);
    IKinematicsAnimated* model = smart_cast<IKinematicsAnimated*>(Visual());
    VERIFY(said && model);

    // The motions are named by the level, and some levels name none for the attack: it rests then.
    const MotionID rest = model->ID_Cycle_Safe(said->startup_animation);
    MotionID attack = model->ID_Cycle_Safe(said->attack_animation);
    if (!attack.valid())
    {
        Msg("! %s: no attack animation [%s] in model [%s], using the idle cycle", cName().c_str(),
            said->attack_animation.c_str(), cNameVisual().c_str());
        attack = rest;
    }
    if (rest.valid())
        model->PlayCycle(rest);
    else
        Msg("! %s: no startup animation [%s] in model [%s], the zone stays unanimated", cName().c_str(),
            said->startup_animation.c_str(), cNameVisual().c_str());
    m_show.set_motions(rest, attack);

    setVisible(TRUE);
    return true;
}

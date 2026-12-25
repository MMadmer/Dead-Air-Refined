//////////////////////////////////////////////////////////////////////
// ExplosiveItem.cpp:	класс для вещи которая взрывается под
//						действием различных хитов (канистры,
//						балоны с газом и т.д.)
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "item/ExplosiveItem.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/ParticlesPlayer.h"

CExplosiveItem::CExplosiveItem() {}
CExplosiveItem::~CExplosiveItem() {}
void CExplosiveItem::Load(LPCSTR section)
{
    inherited::Load(section);
    CExplosive::Load(section);
    // Added by Axel, to enable optional condition use on any item
    m_flags.set(FUsingCondition, READ_IF_EXISTS(pSettings, r_bool, section, "use_condition", true));
    CDelayedActionFuse::Initialize(
        pSettings->r_float(section, "time_to_explode"), pSettings->r_float(section, "condition_to_explode"));
    VERIFY(pSettings->line_exist(section, "set_timer_particles"));
}

void CExplosiveItem::net_Destroy()
{
    inherited::net_Destroy();
    CExplosive::net_Destroy();
}

void CExplosiveItem::Hit(SHit* pHDS)
{
    if (CDelayedActionFuse::isActive())
        pHDS->power = 0.f;
    inherited::Hit(pHDS);
    if (!CDelayedActionFuse::isActive() && CDelayedActionFuse::CheckCondition(GetCondition()))
    {
        //запомнить того, кто взорвал вещь
        SetInitiator(pHDS->who ? pHDS->who->ID() : ID());
    }
}
void CExplosiveItem::StartTimerEffects()
{
    CParticlesPlayer::StartParticles(
        pSettings->r_string(cNameSect().c_str(), "set_timer_particles"), Fvector().set(0, 1, 0), ID());
}
void CExplosiveItem::OnEvent(const GameEvent& event)
{
    CExplosive::OnEvent(event);
    inherited::OnEvent(event);
}
void CExplosiveItem::UpdateCL()
{
    CExplosive::UpdateCL();
    inherited::UpdateCL();
}
void CExplosiveItem::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    if (CDelayedActionFuse::isActive() && CDelayedActionFuse::Update(GetCondition()))
    {
        Fvector normal;
        FindNormal(normal);
        CExplosive::GenExplodeEvent(Position(), normal);
        CParticlesPlayer::StopParticles(ID(), BI_NONE, true);
    }
}

bool CExplosiveItem::shedule_Needed()
{
    //.	return true;

    return (inherited::shedule_Needed() || CDelayedActionFuse::isActive());
}

void CExplosiveItem::ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos)
{
}

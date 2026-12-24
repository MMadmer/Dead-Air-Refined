///////////////////////////////////////////////////////////////
// BottleItem.cpp
// BottleItem - бутылка с напитком, которую можно разбить
///////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "BottleItem.h"
#include "xrMessages.h"
#include "entity_alive.h"
#include "EntityCondition.h"

constexpr float bottleBreakPower = 0.1f;

CBottleItem::CBottleItem() {}
CBottleItem::~CBottleItem() { sndBreaking.destroy(); }
void CBottleItem::Load(LPCSTR section)
{
    inherited::Load(section);

    if (pSettings->line_exist(section, "break_particles"))
        m_sBreakParticles = pSettings->r_string(section, "break_particles");

    if (pSettings->line_exist(section, "break_sound"))
        sndBreaking.create(pSettings->r_string(section, "break_sound"), st_Effect, sg_SourceType);
}

void CBottleItem::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);

    switch (event.type)
    {
    case GE_GRENADE_EXPLODE: BreakToPieces(); break;
    }
}

void CBottleItem::BreakToPieces()
{
    //играем звук
    sndBreaking.play_at_pos(nullptr, Position(), false);

    //отыграть партиклы разбивания
    if (m_sBreakParticles.c_str())
    {
        //показываем эффекты
        CParticlesObject* pStaticPG;
        pStaticPG = CParticlesObject::Create(m_sBreakParticles.c_str(), TRUE);
        pStaticPG->play_at_pos(Position());
    }

    //ликвидировать сам объект
    DestroyObject();
}

void CBottleItem::Hit(SHit* pHDS)
{
    inherited::Hit(pHDS);

    if (pHDS->damage() > bottleBreakPower)
    {
        // Generate Expode event
        Level().Post({ GE_GRENADE_EXPLODE, ID() });
    }
}

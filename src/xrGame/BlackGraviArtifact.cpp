///////////////////////////////////////////////////////////////
// BlackGraviArtifact.cpp
// BlackGraviArtefact - гравитационный артефакт,
// такой же как и обычный, но при получении хита
///////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "BlackGraviArtifact.h"
#include "xrPhysics/PhysicsShell.h"
#include "ParticlesObject.h"
#include "Hit.h"
#include "xrPhysics/IPHWorld.h"

CBlackGraviArtefact::CBlackGraviArtefact()
{
    m_fImpulseThreshold = 10.f;

    m_bStrike = false;
}

void CBlackGraviArtefact::Load(LPCSTR section)
{
    inherited::Load(section);

    m_fImpulseThreshold = pSettings->r_float(section, "impulse_threshold");
    m_sParticleName = pSettings->r_string(section, "particle");
}

bool CBlackGraviArtefact::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return FALSE;

    CParticlesObject* pStaticPG;
    pStaticPG = CParticlesObject::Create("anomaly" DELIMITER "galantine", FALSE);
    Fmatrix pos;
    pos.scale(0.7f, 0.7f, 0.7f);
    pos.translate_over(XFORM().c);

    Fvector vel;
    vel.set(0, 0, 0);
    pStaticPG->UpdateParent(pos, vel);
    pStaticPG->Play(false);

    return TRUE;
}
void CBlackGraviArtefact::UpdateCLChild()
{
    VERIFY(!physics_world()->Processing());
    inherited::UpdateCLChild();

    if (getVisible() && m_pPhysicsShell)
    {
        if (m_bStrike)
        {
            CParticlesObject* pStaticPG;
            pStaticPG = CParticlesObject::Create(m_sParticleName.c_str(), TRUE);
            Fmatrix pos;
            pos.set(XFORM());
            Fvector vel;
            vel.set(0, 0, 0);
            pStaticPG->UpdateParent(pos, vel);
            pStaticPG->Play(false);

            m_bStrike = false;
        }
    }
    else if (H_Parent())
        XFORM().set(H_Parent()->XFORM());
}

void CBlackGraviArtefact::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    if (HDS.impulse > m_fImpulseThreshold)
    {
        m_bStrike = true;
        //чтоб выстрел не повлиял на траекторию полета артефакта
        HDS.impulse = 0;
    }

    inherited::Hit(&HDS);
}


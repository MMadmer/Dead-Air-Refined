///////////////////////////////////////////////////////////////
// BlackGraviArtifact.h
// BlackGraviArtefact - гравитационный артефакт,
// такой же как и обычный, но при получении хита
///////////////////////////////////////////////////////////////

#pragma once
#include "GraviArtifact.h"

class CBlackGraviArtefact : public CGraviArtefact
{
private:
    using inherited = CGraviArtefact;

public:
    CBlackGraviArtefact();

    bool net_Spawn(CSE_Abstract* DC) override;

    void Load(LPCSTR section) override;

    void Hit(SHit* pHDS) override;

protected:
    void UpdateCLChild() override;

    //которого артефакт активизируется
    float m_fImpulseThreshold;

    //флаг, того что артефакт получил хит
    //и теперь может совершить бросок
    bool m_bStrike;

    shared_str m_sParticleName;
};

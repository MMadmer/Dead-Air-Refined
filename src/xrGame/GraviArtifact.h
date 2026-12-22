///////////////////////////////////////////////////////////////
// GraviArtifact.h
// GraviArtefact - гравитационный артефакт, прыгает на месте
// и парит над землей
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CGraviArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CGraviArtefact();
    ~CGraviArtefact() override;

    void Load(LPCSTR section) override;

protected:
    void UpdateCLChild() override;
    //параметры артефакта
    float m_fJumpHeight;
    float m_fEnergy;
};

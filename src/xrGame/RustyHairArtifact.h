///////////////////////////////////////////////////////////////
// RustyHairArtifact.h
// RustyHairArtefact - артефакт ржавые волосы
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CRustyHairArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CRustyHairArtefact();
    ~CRustyHairArtefact() override;

    void Load(LPCSTR section) override;

protected:
};

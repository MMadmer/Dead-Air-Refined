///////////////////////////////////////////////////////////////
// ZudaArtifact.h
// ZudaArtefact - артефакт зуда
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CZudaArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CZudaArtefact();
    ~CZudaArtefact() override;

    void Load(LPCSTR section) override;

protected:
};

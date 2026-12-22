///////////////////////////////////////////////////////////////
// GalantineArtifact.h
// GalantineArtefact - артефакт ведбмин студень
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CGalantineArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CGalantineArtefact();
    ~CGalantineArtefact() override;

    void Load(LPCSTR section) override;

protected:
};

///////////////////////////////////////////////////////////////
// ThornArtifact.h
// ThornArtefact - артефакт колючка
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CThornArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CThornArtefact();
    ~CThornArtefact() override;

    void Load(LPCSTR section) override;

protected:
};

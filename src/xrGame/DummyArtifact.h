///////////////////////////////////////////////////////////////
// DummyArtifact.h
// DummyArtefact - артефакт пустышка
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CDummyArtefact : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CDummyArtefact();
    ~CDummyArtefact() override;

    void Load(LPCSTR section) override;

protected:
};

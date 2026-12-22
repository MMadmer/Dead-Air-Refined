///////////////////////////////////////////////////////////////
// BlackDrops.h
// BlackDrops - черные капли
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CBlackDrops : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CBlackDrops();
    ~CBlackDrops() override;

    void Load(LPCSTR section) override;

protected:
};

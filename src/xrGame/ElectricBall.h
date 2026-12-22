///////////////////////////////////////////////////////////////
// ElectricBall.h
// ElectricBall - артефакт электрический шар
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CElectricBall : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CElectricBall();
    ~CElectricBall() override;

    void Load(LPCSTR section) override;

protected:
    void UpdateCLChild() override;
};

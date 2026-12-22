///////////////////////////////////////////////////////////////
// FadedBall.h
// FadedBall - артефакт блеклый шар
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CFadedBall : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CFadedBall();
    ~CFadedBall() override;

    void Load(LPCSTR section) override;

protected:
};

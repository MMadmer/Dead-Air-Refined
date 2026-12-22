///////////////////////////////////////////////////////////////
// Needles.h
// Needles - артефакт иголки
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"

class CNeedles : public CArtefact
{
private:
    using inherited = CArtefact;

public:
    CNeedles();
    ~CNeedles() override;
};

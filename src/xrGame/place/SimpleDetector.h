#pragma once
#include "item/CustomDetector.h"

class CUIArtefactDetectorSimple;

class CSimpleDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CSimpleDetector() : inherited(1) {}

protected:
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorSimple& ui();
};

#pragma once
#include "item/CustomDetector.h"
#include "place/detector_ranks.h"

class CUIArtefactDetectorSimple;

class CSimpleDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CSimpleDetector() : inherited(g_detector_ranks->simple) {}

protected:
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorSimple& ui();
};

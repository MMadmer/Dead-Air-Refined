#pragma once
#include "CustomDetector.h"

class CUIArtefactDetectorSimple;

class CSimpleDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CSimpleDetector();
    ~CSimpleDetector() override;

protected:
    //.	virtual void 	UpdateZones					();
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorSimple& ui();
};

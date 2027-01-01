#pragma once
#include "item/CustomDetector.h"
#include "place/detector_ranks.h"
class CUIArtefactDetectorAdv;

class CAdvancedDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CAdvancedDetector() : inherited(g_detector_ranks->advanced) {}

    void on_a_hud_attach() override;
    void on_b_hud_detach() override;

protected:
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorAdv& ui();
};

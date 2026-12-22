#pragma once
#include "CustomDetector.h"
class CUIArtefactDetectorAdv;

class CAdvancedDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CAdvancedDetector();
    ~CAdvancedDetector() override;
    void on_a_hud_attach() override;
    void on_b_hud_detach() override;

protected:
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorAdv& ui();
};

//	static void 		BoneCallback					(CBoneInstance *B);

#pragma once
#include "xrEngine/Effector.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/EffectorPP.h"

class CPPEffectorCustom : public CEffectorPP
{
    using inherited = CEffectorPP;

public:
    CPPEffectorCustom(const SPPInfo& ppi, bool one_instance = false, bool destroy_from_engine = true);

protected:
    bool Process(SPPInfo& pp) override;

    // update factor; if return FALSE - destroy
    virtual bool update() { return true; }

private:
    SPPInfo m_state;

protected:
    float m_factor;
};

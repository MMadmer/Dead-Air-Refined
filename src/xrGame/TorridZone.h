#pragma once
#include "MosquitoBald.h"

class CObjectAnimator;

class CTorridZone : public CMosquitoBald
{
private:
    using inherited = CCustomZone;
    CObjectAnimator* m_animator;

public:
    CTorridZone();
    ~CTorridZone() override;
    void UpdateWorkload(u32 dt) override;
    bool net_Spawn(CSE_Abstract* DC) override;

    bool IsVisibleForZones() override { return true; }
    bool Wanders() const override { return true; }
    bool Enable() override;
    bool Disable() override;

    // Lain: added
    bool light_in_slow_mode() override;
    bool AlwaysTheCrow() override;
};

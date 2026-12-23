#pragma once
#include "CustomZone.h"

class CRadioactiveZone : public CCustomZone
{
private:
    using inherited = CCustomZone;

public:
    CRadioactiveZone();
    ~CRadioactiveZone() override;

    void Load(LPCSTR section) override;
    void Affect(SZoneObjectInfo* O) override;
    void feel_touch_new(IGameObject* O) override;
    void UpdateWorkload(u32 dt) override; // related to fast-mode optimizations
    bool feel_touch_contact(IGameObject* O) override;

    // The share of the zone's power at a point: of its bounding sphere, and in a zone of several shapes of the
    // nearest one.
    float PowerAt(const Fvector& point);

protected:
    bool BlowoutState() override;
};

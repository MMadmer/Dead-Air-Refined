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
    float nearest_shape_radius(SZoneObjectInfo* O);

protected:
    bool BlowoutState() override;
};

#pragma once

#include "CustomZone.h"

class CMosquitoBald : public CCustomZone
{
private:
    using inherited = CCustomZone;

public:
    CMosquitoBald();
    ~CMosquitoBald() override;

    void Load(LPCSTR section) override;

    void Affect(SZoneObjectInfo* O) override;

protected:
    bool BlowoutState() override;
    void UpdateSecondaryHit() override;
    //для того чтобы blowout обновился один раз
    //после того как зона перключилась в другое состояние
    bool m_bLastBlowoutUpdate;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

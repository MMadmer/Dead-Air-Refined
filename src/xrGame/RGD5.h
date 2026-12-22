#pragma once

#include "Grenade.h"

class CRGD5 : public CGrenade
{
    using inherited = CGrenade;

public:
    CRGD5() {}
    ~CRGD5() override {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject, CExplosive);
};

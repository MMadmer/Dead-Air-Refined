#pragma once

#include "Grenade.h"

class CF1 : public CGrenade
{
    using inherited = CGrenade;

public:
    CF1() {}
    ~CF1() override {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject, CExplosive);
};

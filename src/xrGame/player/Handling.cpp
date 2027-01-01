// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/Handling.h"

#include "base/tuned_number.h"

void Handling::Load(const CInifile& ini, const pcstr section)
{
    const Handling usual;
    one_hand_dispersion = tuned_number(ini, section, "one_hand_dispersion", usual.one_hand_dispersion, 1.f, 10.f);
    one_hand_recoil = tuned_number(ini, section, "one_hand_recoil", usual.one_hand_recoil, 1.f, 10.f);
    one_hand_relax = tuned_number(ini, section, "one_hand_relax", usual.one_hand_relax, 0.1f, 1.f);
    pickup_reach = tuned_number(ini, section, "pickup_reach", usual.pickup_reach, 0.5f, 4.f);
    pickup_miss = tuned_number(ini, section, "pickup_miss", usual.pickup_miss, 0.1f, 2.f);
}

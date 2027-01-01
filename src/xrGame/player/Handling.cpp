// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/Handling.h"

#include "base/tuned_number.h"

namespace
{
const Tuning::Table<Handling> g_player_hands{"engine_player_hands"};

struct HandlingKey
{
    pcstr key;
    float Handling::* number;
    float least, most;
};

constexpr HandlingKey handling_keys[]{{"one_hand_dispersion", &Handling::one_hand_dispersion, 1.f, 10.f},
    {"one_hand_recoil", &Handling::one_hand_recoil, 1.f, 10.f}, {"one_hand_relax", &Handling::one_hand_relax, 0.1f, 1.f},
    {"pickup_reach", &Handling::pickup_reach, 0.5f, 4.f}, {"pickup_miss", &Handling::pickup_miss, 0.1f, 2.f}};
} // namespace

void Handling::Read(const Tuning::Section& in)
{
    for (const HandlingKey& one : handling_keys)
        in(this->*one.number, one.key, one.least, one.most);
}

void Handling::Load(const CInifile& ini, const pcstr section)
{
    const Handling& usual = *g_player_hands;
    for (const HandlingKey& one : handling_keys)
        this->*one.number = tuned_number(ini, section, one.key, usual.*one.number, one.least, one.most);
}

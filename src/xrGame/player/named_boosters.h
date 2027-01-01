// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The boosters that modules declare in their mod.ltx ([boosters], xrXms/xms_interface.h; docs/dead-air/MODDING.md): what one
// gives, who starts it (xms.boosters), who hears that it began and ended, and how a save keeps what is left of it.
#pragma once

#include "alife/save_components.h"
#include "base/ModApi.h"
#include "object/condition/Vitals.h"

#include <string_view>

class CActorCondition;
namespace XMS { struct BoosterRow; }

namespace ModApi
{
extern const Part boosters; // xms.boosters
}

namespace named_boosters
{
[[nodiscard]] const XMS::BoosterRow* declared(std::string_view name);
// What it gives for so many real seconds. A key that no medicine has and a value out of its range are lines of the log.
[[nodiscard]] vitals::NamedMedicine medicine(const XMS::BoosterRow& row, float seconds);
void tell_end(const shared_str& name);
} // namespace named_boosters

// What is left of them, beside the save. A booster whose module is gone is gone with it.
class NamedBoosters final : public SaveComponents::State
{
    CActorCondition& m_conditions;

public:
    NamedBoosters(CActorCondition& conditions, u16 player, pcstr section);
    ~NamedBoosters();

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;
};

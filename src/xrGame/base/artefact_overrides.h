// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers of an artefact that scripts give it in place of those of its section, and how the extension save keeps them
// (the chunk AFO1, docs/dead-air/SAVE_COMPATIBILITY.md).
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <optional>
#include <string_view>

// In the order of the save: a bit of its mask and a place among its values each.
enum class ArtefactValue : u32
{
    Weight,
    Health,
    Radiation,
    Satiety,
    Power,
    Bleeding,
    CarryWeight,
    Immunities, // the first of them
    Count = Immunities + 9
};

inline constexpr u32 artefactOverrideValueCount = u32(ArtefactValue::Count);

// The hits whose immunities the save knows.
inline constexpr ALife::EHitType artefact_immunities[]{ALife::eHitTypeBurn, ALife::eHitTypeStrike, ALife::eHitTypeShock,
    ALife::eHitTypeWound, ALife::eHitTypeRadiation, ALife::eHitTypeTelepatic, ALife::eHitTypeChemicalBurn,
    ALife::eHitTypeExplosion, ALife::eHitTypeFireWound};
static_assert(u32(ArtefactValue::Immunities) + std::size(artefact_immunities) == artefactOverrideValueCount);

// What the scripts call each of them in the entity of an artefact.
inline constexpr std::array<std::string_view, artefactOverrideValueCount> artefact_value_names{"weight",
    "health_restore_speed", "radiation_restore_speed", "satiety_restore_speed", "power_restore_speed",
    "bleeding_restore_speed", "additional_inventory_weight", "burn_immunity", "strike_immunity", "shock_immunity",
    "wound_immunity", "radiation_immunity", "telepatic_immunity", "chemical_burn_immunity", "explosion_immunity",
    "fire_wound_immunity"};

[[nodiscard]] std::optional<ArtefactValue> artefact_value_named(std::string_view name);

// One artefact's: the bits of `changedMask` say which of the values a script gave, the others are those it had beside them.
struct SArtefactOverrideSaveState
{
    static constexpr u32 known_mask = (1u << artefactOverrideValueCount) - 1u;

    u32 sectionChecksum{};
    u32 changedMask{};
    float values[artefactOverrideValueCount]{};
    u16 objectId{u16(-1)};

    // It says something, and nothing that is no number.
    [[nodiscard]] bool valid() const;
};

// The records of the artefacts that are not on the level: what a save brought and what those that went offline left. Each
// waits for its artefact to come, one for an id.
class WaitingArtefactOverrides
{
public:
    // In place of all there are.
    void stage(const xr_vector<SArtefactOverrideSaveState>& records);
    void keep(const SArtefactOverrideSaveState& record);
    // What waits for the artefact of this id, if it was of this section then; it waits no more either way.
    [[nodiscard]] std::optional<SArtefactOverrideSaveState> take(u16 id, u32 section_checksum);
    [[nodiscard]] const SArtefactOverrideSaveState* find(u16 id, u32 section_checksum) const;
    void forget(u16 id) { m_records.erase(id); }
    void clear() { m_records.clear(); }

private:
    xr_flat_hash_map<u16, SArtefactOverrideSaveState> m_records;
};

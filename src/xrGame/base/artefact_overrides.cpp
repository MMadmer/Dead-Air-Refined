// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/artefact_overrides.h"

std::optional<ArtefactValue> artefact_value_named(const std::string_view name)
{
    const auto found = std::ranges::find(artefact_value_names, name);
    if (found == artefact_value_names.end())
        return std::nullopt;
    return ArtefactValue(u32(found - artefact_value_names.begin()));
}

bool SArtefactOverrideSaveState::valid() const
{
    if (objectId == u16(-1) || !(changedMask & known_mask))
        return false;
    for (u32 place = 0; place < artefactOverrideValueCount; ++place)
    {
        if (changedMask & 1u << place && !std::isfinite(values[place]))
            return false;
    }
    return true;
}

void WaitingArtefactOverrides::stage(const xr_vector<SArtefactOverrideSaveState>& records)
{
    clear();
    m_records.reserve(records.size());
    for (const SArtefactOverrideSaveState& record : records)
        keep(record);
}

void WaitingArtefactOverrides::keep(const SArtefactOverrideSaveState& record)
{
    if (record.valid())
        m_records.insert_or_assign(record.objectId, record);
}

std::optional<SArtefactOverrideSaveState> WaitingArtefactOverrides::take(const u16 id, const u32 section_checksum)
{
    const auto found = m_records.find(id);
    if (found == m_records.end())
        return std::nullopt;
    const SArtefactOverrideSaveState record = found->second;
    m_records.erase(found);
    return record.sectionChecksum == section_checksum ? std::optional(record) : std::nullopt;
}

const SArtefactOverrideSaveState* WaitingArtefactOverrides::find(const u16 id, const u32 section_checksum) const
{
    const auto found = m_records.find(id);
    return found != m_records.end() && found->second.sectionChecksum == section_checksum ? &found->second : nullptr;
}

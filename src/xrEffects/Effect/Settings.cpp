// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Effect.h"

namespace effects
{
const Setting* Settings::find(const std::string_view name) const
{
    const auto found = m_all.find(name);
    return found == m_all.end() ? nullptr : &found->second;
}

float Settings::number(const std::string_view name, const float otherwise) const
{
    const Setting* const found = find(name);
    return found && found->width ? found->number[0] : otherwise;
}

float Settings::number_at(const std::string_view name, const float otherwise, const u32 quality) const
{
    const Setting* const found = find(name);
    return found && found->width ? found->number[std::min<u32>(quality, found->width - 1u)] : otherwise;
}

bool Settings::truth(const std::string_view name, const bool otherwise) const { return number(name, otherwise ? 1.f : 0.f) != 0; }

std::string_view Settings::text(const std::string_view name, const std::string_view otherwise) const
{
    const Setting* const found = find(name);
    return found && !found->text.empty() ? std::string_view(found->text) : otherwise;
}
} // namespace effects

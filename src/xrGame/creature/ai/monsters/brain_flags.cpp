// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/ai/monsters/brain_flags.h"

bool BrainFlags::names(const std::string_view name)
{
    const auto stands = [](const char letter) {
        return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') ||
            letter == '_' || letter == '-' || letter == '.';
    };
    return !name.empty() && name.size() <= longest_name && std::ranges::all_of(name, stands);
}

bool BrainFlags::set(const pcstr name, const bool raised)
{
    if (!name || !names(name))
        return false;
    const shared_str flag(name);
    const auto own = std::find(m_raised.begin(), m_raised.end(), flag);
    if (!raised)
    {
        if (own != m_raised.end())
            m_raised.erase(own);
        return true;
    }
    if (own != m_raised.end())
        return true;
    if (m_raised.size() >= most)
        return false;
    m_raised.push_back(flag);
    return true;
}

bool BrainFlags::raised(const shared_str& name) const
{
    return std::find(m_raised.begin(), m_raised.end(), name) != m_raised.end();
}

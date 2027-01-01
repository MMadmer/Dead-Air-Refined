// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/tuned_number.h"

#include <cmath>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>

namespace
{
// A section is read anew with every object of it.
bool first_time(pcstr section, pcstr key)
{
    static std::mutex lock;
    static std::set<std::pair<std::string, std::string>> told;
    const std::scoped_lock guard(lock);
    return told.emplace(section, key).second;
}
} // namespace

float tuned_number(
    const CInifile& ini, const pcstr section, const pcstr key, const float usual, const float least, const float most)
{
    if (!ini.line_exist(section, key))
        return usual;
    const pcstr written = ini.r_string(section, key);
    const pcstr text = written ? written : "";
    char* end{};
    const float number = std::strtof(text, &end);
    const bool is_number = end != text && std::isfinite(number);
    const float taken = is_number ? std::clamp(number, least, most) : usual;
    if ((!is_number || taken != number) && first_time(section, key))
        Msg("! [%s] %s = %s: it is a number from %g to %g, taken as %g", section, key, text, least, most, taken);
    return taken;
}

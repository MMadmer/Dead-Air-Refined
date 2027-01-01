// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/blow_feel.h"

#include "xrNet/Text.h"

BlowRules::BlowRules(const CInifile& ini, const shared_str& section)
{
    const auto read = [&](const pcstr key, float& value, const float least, const float most) {
        if (!ini.line_exist(section.c_str(), key))
            return;
        const pcstr words = ini.r_string(section.c_str(), key);
        float given{};
        if (!words || !Net::ReadNumber(Net::Trim(words), given) || !std::isfinite(given))
        {
            Msg("! [%s] %s = %s is no number: %g is taken", section.c_str(), key, words ? words : "", value);
            return;
        }
        value = std::clamp(given, least, most);
        if (value != given)
            Msg("! [%s] %s = %s is not within %g..%g: %g is taken", section.c_str(), key, words, least, most, value);
    };

    read("hard_push", m_hard_push, 1.f, 10000.f);
    read("hard_wound", m_hard_wound, .01f, 100.f);

    constexpr struct
    {
        Part part;
        pcstr aim, step;
    } keys[] = {
        {Part::body, "aim_body", "step_body"},
        {Part::head, "aim_head", "step_head"},
        {Part::arm, "aim_arm", "step_arm"},
        {Part::leg, "aim_leg", "step_leg"},
    };
    for (const auto& [part, aim, step] : keys)
    {
        Felt& most = m_most[size_t(part)];
        read(aim, most.aim, 0.f, 1.f);
        read(step, most.step, 0.f, 1.f);
    }
}

BlowRules::Felt BlowRules::felt(const Part part, const float impulse, const float wound) const
{
    const float force = std::min(std::max(impulse / m_hard_push, wound / m_hard_wound), 1.f);
    const Felt& most = m_most[size_t(part)];
    return {force * most.aim, force * most.step};
}

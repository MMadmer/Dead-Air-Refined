// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "item/hud_marks_def.h"
#include "base/section_reader.h"

HudMarksDef::HudMarksDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);
    if (!ini.section_exist(read.section()))
        return;

    constexpr std::string_view prefix = "marks_";
    for (const auto& [key, line] : ini.r_section(read.section()).Data)
    {
        if (!key.size() || !line.size() || !std::string_view(key.c_str()).starts_with(prefix))
            continue;

        HudMarks said;
        for (int i = 0, count = _GetItemCount(line.c_str()); i < count; ++i)
        {
            string128 item;
            string32 word;
            float value;
            // The settings keep no blanks outside of quotes: the word and the number stand together.
            if (scan(_GetItem(line.c_str(), i, item), until(" +-.0123456789", word), ' ', value) != 2)
                Msg("! [%s]: %s: '%s' is no word and number", section.c_str(), key.c_str(), item);
            else if (const auto moment = combat::moment_named(word))
                said.marks.push_back({*moment, std::clamp(value, 0.f, 1.f)});
            else if (!xr_strcmp(word, "length"))
                said.length = std::max(value, 0.f);
            else
                Msg("! [%s]: %s: there is no '%s'", section.c_str(), key.c_str(), word);
        }

        string256 motion;
        strconcat(sizeof(motion), motion, "anm_", key.c_str() + prefix.size());
        m_motions.insert_or_assign(shared_str(motion), std::move(said));
    }
}

const HudMarks* HudMarksDef::of(const shared_str& motion) const
{
    const auto found = m_motions.find(motion);
    return found != m_motions.end() ? &found->second : nullptr;
}

#include "stdafx.h"

#include "SoundNames.h"
#include "SoundRender_Core.h"
#include "SoundRender_Source.h"

#include "xrCore/Hitches.h"
#include "xrCore/XMS/xms_assets.h"

namespace
{
// A module's description of a sound wins over what its .ogg states.
void apply_description(const XMS::Assets::Sound* s, SoundHeader& header)
{
    if (!s)
        return;
    if (s->has_min)
        header.min_distance = s->min_distance;
    if (s->has_max)
        header.max_distance = s->max_distance;
    if (s->has_volume)
        header.base_volume = s->volume;
    if (s->has_ai)
        header.max_ai_distance = s->ai_distance;
    if (!s->has_type)
        return;

    u32 type = 0;
    for (const xr_string& word : s->type)
    {
        if (u32 one; SoundNames::type_of(word, one))
            type |= one;
        else
            Msg("! %s: '%s' is no sound type - left out", s->file.c_str(), word.c_str());
    }
    header.game_type = type;
}
} // namespace

bool CSoundRender_Source::load(pcstr name, SoundCatalog& catalog)
{
    const Hitches::Scope work(Hitches::Work::Sound, name);
    m_name = name;

    string_path path;
    strconcat(path, name, ".ogg");
    FS.update_path(path, FS.exist("$level$", path) ? "$level$" : "$game_sounds$", path);
    if (!FS.exist(path))
    {
        Msg("~ SOUND: there is no '%s'", name);
        return false;
    }
    m_path = path;
    if (!catalog.describe(path, m_header))
        return false;

    // A sound a module describes keeps its encoder's tags: its parameters are the description's.
    const XMS::Assets::Sound* described = XMS::Assets::FindSound(name);
    apply_description(described, m_header);
    m_bus = SoundRender->mix().named(name, described ? described->bus.c_str() : "");
    if (!m_header.stated && !described)
        Msg("! SOUND: %s states no parameters", path);
    if (m_header.max_ai_distance >= .1f && m_header.max_distance >= .1f)
        return true;
    Msg("! SOUND: %s cannot be played: it is heard no farther than %.2f m", path, m_header.max_distance);
    return false;
}

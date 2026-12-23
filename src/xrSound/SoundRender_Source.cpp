#include "stdafx.h"

#include "SoundRender_Source.h"

#include "xrCore/Hitches.h"
#include "xrCore/XMS/xms_assets.h"
#include "xrServerEntities/ai_sounds.h"

namespace
{
// A module's description of a sound wins over what its .ogg states.
// True: a description of a module's says the sound's parameters.
bool apply_description(pcstr name, SoundHeader& header)
{
    const XMS::Assets::Sound* s = XMS::Assets::FindSound(name);
    if (!s)
        return false;
    if (s->has_min)
        header.min_distance = s->min_distance;
    if (s->has_max)
        header.max_distance = s->max_distance;
    if (s->has_volume)
        header.base_volume = s->volume;
    if (s->has_ai)
        header.max_ai_distance = s->ai_distance;
    if (!s->has_type)
        return true;

    // the game's sound types by their names in ai_sounds.h, without SOUND_TYPE_ and in lower case
    static constexpr std::pair<pcstr, u32> types[] = {
        {"no_sound", SOUND_TYPE_NO_SOUND}, {"weapon", SOUND_TYPE_WEAPON}, {"item", SOUND_TYPE_ITEM},
        {"monster", SOUND_TYPE_MONSTER}, {"anomaly", SOUND_TYPE_ANOMALY}, {"world", SOUND_TYPE_WORLD},
        {"picking_up", SOUND_TYPE_PICKING_UP}, {"dropping", SOUND_TYPE_DROPPING}, {"hiding", SOUND_TYPE_HIDING},
        {"taking", SOUND_TYPE_TAKING}, {"using", SOUND_TYPE_USING}, {"shooting", SOUND_TYPE_SHOOTING},
        {"empty_clicking", SOUND_TYPE_EMPTY_CLICKING}, {"bullet_hit", SOUND_TYPE_BULLET_HIT},
        {"recharging", SOUND_TYPE_RECHARGING}, {"dying", SOUND_TYPE_DYING}, {"injuring", SOUND_TYPE_INJURING},
        {"step", SOUND_TYPE_STEP}, {"talking", SOUND_TYPE_TALKING}, {"attacking", SOUND_TYPE_ATTACKING},
        {"eating", SOUND_TYPE_EATING}, {"idle", SOUND_TYPE_IDLE}, {"object_breaking", SOUND_TYPE_OBJECT_BREAKING},
        {"object_colliding", SOUND_TYPE_OBJECT_COLLIDING}, {"object_exploding", SOUND_TYPE_OBJECT_EXPLODING},
        {"ambient", SOUND_TYPE_AMBIENT}, {"item_picking_up", SOUND_TYPE_ITEM_PICKING_UP},
        {"item_dropping", SOUND_TYPE_ITEM_DROPPING}, {"item_hiding", SOUND_TYPE_ITEM_HIDING},
        {"item_taking", SOUND_TYPE_ITEM_TAKING}, {"item_using", SOUND_TYPE_ITEM_USING},
        {"weapon_shooting", SOUND_TYPE_WEAPON_SHOOTING}, {"weapon_empty_clicking", SOUND_TYPE_WEAPON_EMPTY_CLICKING},
        {"weapon_bullet_hit", SOUND_TYPE_WEAPON_BULLET_HIT}, {"weapon_recharging", SOUND_TYPE_WEAPON_RECHARGING},
        {"monster_dying", SOUND_TYPE_MONSTER_DYING}, {"monster_injuring", SOUND_TYPE_MONSTER_INJURING},
        {"monster_step", SOUND_TYPE_MONSTER_STEP}, {"monster_talking", SOUND_TYPE_MONSTER_TALKING},
        {"monster_attacking", SOUND_TYPE_MONSTER_ATTACKING}, {"monster_eating", SOUND_TYPE_MONSTER_EATING},
        {"anomaly_idle", SOUND_TYPE_ANOMALY_IDLE}, {"world_object_breaking", SOUND_TYPE_WORLD_OBJECT_BREAKING},
        {"world_object_colliding", SOUND_TYPE_WORLD_OBJECT_COLLIDING},
        {"world_object_exploding", SOUND_TYPE_WORLD_OBJECT_EXPLODING}, {"world_ambient", SOUND_TYPE_WORLD_AMBIENT},
    };
    u32 type = 0;
    for (const xr_string& word : s->type)
    {
        const auto it = std::ranges::find_if(types, [&word](const auto& t) { return word == t.first; });
        if (it != std::end(types))
            type |= it->second;
        else
            Msg("! %s: '%s' is no sound type - left out", s->file.c_str(), word.c_str());
    }
    header.game_type = type;
    return true;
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
    const bool described = apply_description(name, m_header);
    if (!m_header.stated && !described)
        Msg("! SOUND: %s states no parameters", path);
    if (m_header.max_ai_distance >= .1f && m_header.max_distance >= .1f)
        return true;
    Msg("! SOUND: %s cannot be played: it is heard no farther than %.2f m", path, m_header.max_distance);
    return false;
}

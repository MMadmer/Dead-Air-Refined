// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/creature_part.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/parts/alien_view.h"
#include "ai/monsters/parts/carry_off.h"
#include "ai/monsters/parts/critical_blows.h"
#include "ai/monsters/parts/detection.h"
#include "ai/monsters/parts/disarm.h"
#include "ai/monsters/parts/exhausting_blows.h"
#include "ai/monsters/parts/fake_death.h"
#include "ai/monsters/parts/flames.h"
#include "ai/monsters/parts/flying_things.h"
#include "ai/monsters/parts/friends.h"
#include "ai/monsters/parts/glow.h"
#include "ai/monsters/parts/gravi_wave.h"
#include "ai/monsters/parts/heavy_step.h"
#include "ai/monsters/parts/mind_control.h"
#include "ai/monsters/parts/pack_scenes.h"
#include "ai/monsters/parts/phantom.h"
#include "ai/monsters/parts/phantoms.h"
#include "ai/monsters/parts/psy_grip.h"
#include "ai/monsters/parts/shield.h"
#include "ai/monsters/parts/stomp.h"
#include "ai/monsters/parts/swoop.h"
#include "ai/monsters/parts/telekinesis_part.h"
#include "ai/monsters/parts/unseen.h"
#include "ai/monsters/parts/vampirism.h"
#include "ai/monsters/parts/veil.h"
#include "ai/monsters/parts/wings.h"
#include "sound_player.h"
#include "ai/monsters/monster_sound_defs.h"
#include "CustomMonster.h"
#include "GameObject.h"

void CreaturePart::add_sound(pcstr line, u32 priority, u32 channels, u32 id) const
{
    const pcstr section = body.cNameSect().c_str();
    if (pSettings->line_exist(section, line))
    {
        body.sound().add(pSettings->r_string(section, line), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
            priority, channels, id, body.get_head_bone_name());
    }
}

namespace CreatureParts
{
namespace
{
template <class Part>
xr_unique_ptr<CreaturePart> make(CBaseMonster& body)
{
    return xr_unique_ptr<CreaturePart>(xr_new<Part>(body));
}

constexpr Kind kinds[] = {
    {"alien_view", make<AlienView>},
    {"carry_off", make<CarryOff>},
    {"critical_blows", make<CriticalBlows>},
    {"detection", make<Detection>},
    {"disarm", make<Disarm>},
    {"exhausting_blows", make<ExhaustingBlows>},
    {"fake_death", make<FakeDeath>},
    {"flames", make<Flames>},
    {"flying_things", make<FlyingThings>},
    {"friends", make<Friends>},
    {"glow", make<Glow>},
    {"gravi_wave", make<GraviWave>},
    {"heavy_step", make<HeavyStep>},
    {"mind_control", make<MindControl>},
    {"pack_scenes", make<PackScenes>},
    {"phantom", make<Phantom>},
    {"phantoms", make<Phantoms>},
    {"psy_grip", make<PsyGrip>},
    {"shield", make<Shield>},
    {"stomp", make<Stomp>},
    {"swoop", make<Swoop>},
    {"telekinesis", make<TelekinesisPart>},
    {"unseen", make<Unseen>},
    {"vampirism", make<Vampirism>},
    {"veil", make<Veil>},
    {"wings", make<Wings>},
};
} // namespace

std::span<const Kind> all() { return kinds; }

const Kind* find(std::string_view name)
{
    const auto found = std::ranges::find(kinds, name, &Kind::name);
    return found == std::end(kinds) ? nullptr : found;
}
} // namespace CreatureParts

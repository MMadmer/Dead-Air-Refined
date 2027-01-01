// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/parts/fragile_part.h"

#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "base/game_event.h"
#include "base/xrMessages.h"
#include "object/struck_things.h"

namespace Parts
{
void Fragile::load(const pcstr section)
{
    m_effect = pSettings->read_if_exists<pcstr>(section, "break_particles", nullptr);
    if (pSettings->line_exist(section, "break_sound"))
        m_sound.create(pSettings->r_string(section, "break_sound"), st_Effect, sg_SourceType);
}

void Fragile::hit(SHit& hit)
{
    if (hit.damage() > g_struck_things->breaks_from)
        Level().Post({ GE_GRENADE_EXPLODE, object().ID() });
}

void Fragile::event(const GameEvent& event)
{
    // One with a blast is the explosion of something that explodes.
    const bool breaks = event.type == GE_GRENADE_EXPLODE && !std::holds_alternative<GameEvent::Blast>(event.payload);
    if (!breaks || std::exchange(m_broken, true))
        return;

    // The sound outlives the thing that made it.
    Fvector place = object().Position();
    m_sound.play_no_feedback(nullptr, 0, 0.f, &place);
    if (m_effect.size())
        CParticlesObject::Create(m_effect.c_str(), TRUE)->play_at_pos(place);
    object().DestroyObject();
}
} // namespace Parts

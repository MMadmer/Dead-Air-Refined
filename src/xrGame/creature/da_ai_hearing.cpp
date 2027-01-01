// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/da_ai_senses.h"
#include "creature/da_ai_npc.h"
#include "creature/da_ai_profile.h"
#include "creature/da_ai_tactics.h"
#include "xrCore/Tuning.h"

#include "player/Actor.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/danger_object.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "item/Missile.h"
#include "creature/sound_memory_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "item/Grenade.h"
#include "item/Weapon.h"
#include "creature/ai/perception/beliefs.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "level/da_ai.h"
#include "creature/da_ai_knowledge.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"

namespace DaAi::Sense
{
namespace
{
struct Ear
{
    float best;
    u32 bursts_kept;
    void Read(const Tuning::Section& in)
    {
        in(best, "best");
        in(bursts_kept, "bursts_kept", 1);
    }
};
const Tuning::Table<Ear> g_ear{"engine_npc_ear"};

bool is_type(u32 type, u32 mask) { return (type & mask) == mask; }

Noise kind_of(u32 type)
{
    if (is_type(type, SOUND_TYPE_WEAPON_SHOOTING))
        return Noise::shot;
    if (is_type(type, SOUND_TYPE_WEAPON_BULLET_HIT))
        return Noise::impact;
    if (is_type(type, SOUND_TYPE_WEAPON_RECHARGING))
        return Noise::reload;
    if (is_type(type, SOUND_TYPE_OBJECT_EXPLODING))
        return Noise::explosion;
    if (is_type(type, SOUND_TYPE_MONSTER_STEP))
        return Noise::step;
    if (is_type(type, SOUND_TYPE_MONSTER))
        return Noise::voice;
    if (is_type(type, SOUND_TYPE_ITEM) || is_type(type, SOUND_TYPE_WEAPON))
        return Noise::item;
    if (is_type(type, SOUND_TYPE_WORLD_OBJECT_BREAKING) || is_type(type, SOUND_TYPE_WORLD_OBJECT_COLLIDING))
        return Noise::impact;
    return Noise::count;
}

// What the ears are told of a source: a sound playing away from its object (a ricochet, a bullet whine) tells where it
// plays, not who caused it.
Noise kind_of(u32 type, const IGameObject* who, const IGameObject* root, const Fvector& position)
{
    const Noise kind = kind_of(type);
    if (kind == Noise::count)
        return kind;
    if (root && root->Position().distance_to_sqr(position) > _sqr(config().detached_m))
        return Noise::impact;
    return kind == Noise::reload && smart_cast<const CMissile*>(who) ? Noise::grenade_draw : kind;
}

Source source_of(Noise kind)
{
    switch (kind)
    {
    case Noise::shot:
    case Noise::explosion: return Source::heard_shot;
    case Noise::step:
    case Noise::landing: return Source::heard_step;
    case Noise::reload:
    case Noise::grenade_draw: return Source::heard_reload;
    case Noise::voice: return Source::heard_voice;
    default: return Source::heard_item;
    }
}

const Linear& error_model(Noise kind)
{
    const Config& c = config();
    switch (kind)
    {
    case Noise::shot:
    case Noise::explosion: return c.heard_shot;
    case Noise::step:
    case Noise::landing: return c.heard_step;
    default: return c.heard_other;
    }
}

bool silenced(const CEntityAlive& shooter)
{
    const CInventoryOwner* owner = smart_cast<const CInventoryOwner*>(&shooter);
    const CWeapon* weapon = owner ? smart_cast<const CWeapon*>(owner->inventory().ActiveItem()) : nullptr;
    return weapon && weapon->IsSilencerAttached();
}

const SenseState::Repeat* repeat_of(
    const CAI_Stalker& hearer, const SenseState& state, u16 source, Noise kind, const Fvector& position)
{
    const Config& c = config();
    const u32 now = Device.dwTimeGlobal;
    // A calm NPC far from the player takes a distant fight's gunfire as fewer observations; its first shot counts.
    const NpcState* self = hearer.da_ai();
    const bool coarse = self && self->distant && self->calm;
    const u32 period = coarse ? _max(c.heard_repeat_far_ms, c.heard_repeat_ms) : c.heard_repeat_ms;
    const float reach = coarse ? _max(c.heard_repeat_far_m, c.heard_repeat_m) : c.heard_repeat_m;
    for (const SenseState::Repeat& entry : state.repeats)
    {
        if (entry.source == source && entry.kind == kind && now < entry.time + period &&
            entry.position.distance_to_sqr(position) <= _sqr(reach))
        {
            return &entry;
        }
    }
    return nullptr;
}

void remember_repeat(SenseState& state, u16 source, Noise kind, const Fvector& position, const Estimate& estimate)
{
    if (!config().heard_repeat_ms)
        return;
    auto slot = std::find_if(state.repeats.begin(), state.repeats.end(),
        [source, kind](const SenseState::Repeat& entry) { return entry.source == source && entry.kind == kind; });
    if (slot == state.repeats.end())
    {
        if (state.repeats.size() < g_ear->bursts_kept)
            slot = state.repeats.emplace(state.repeats.end());
        else
        {
            slot = std::min_element(state.repeats.begin(), state.repeats.end(),
                [](const SenseState::Repeat& a, const SenseState::Repeat& b) { return a.time < b.time; });
        }
    }
    *slot = {estimate, position, Device.dwTimeGlobal, source, kind};
}

// The danger the stock danger manager derives from a sound entry (CDangerManager::add(CSoundObject)).
u32 danger_type(const CAI_Stalker& hearer, u32 type, const CEntityAlive* source)
{
    if (is_type(type, SOUND_TYPE_BULLET_HIT))
        return CDangerObject::eDangerTypeBulletRicochet;
    if (is_type(type, SOUND_TYPE_WEAPON_SHOOTING))
        return CDangerObject::eDangerTypeAttackSound;
    if (is_type(type, SOUND_TYPE_INJURING))
    {
        if (source && smart_cast<const CActor*>(source) && !hearer.is_relation_enemy(source))
            return CDangerObject::eDangerTypeDummy;
        return CDangerObject::eDangerTypeEntityAttacked;
    }
    if (is_type(type, SOUND_TYPE_DYING))
        return CDangerObject::eDangerTypeEntityDeath;
    if (source && hearer.is_relation_enemy(source) && !HeldFire::between(hearer, *source))
        return CDangerObject::eDangerTypeEnemySound;
    return CDangerObject::eDangerTypeDummy;
}

SenseState* hearing_state(const CAI_Stalker& hearer)
{
    const NpcState* state = hearer.da_ai();
    return feature(Feature::hearing) && state && !state->dead ? state->sense : nullptr;
}

// The localisation error of a heard sound: worse with distance, a suppressor and a poor ear.
float heard_error(const CAI_Stalker& hearer, Noise kind, float distance, bool silenced)
{
    const Config& c = config();
    float err = error_model(kind).at(distance);
    if (silenced)
        err *= c.heard_silenced_mult;
    return err * _max(c.heard_skill_base - profile(hearer).hear_skill, g_ear->best);
}

Estimate heard_estimate(const CAI_Stalker& hearer, const CGameObject* who, Noise kind, const Fvector& position,
    bool silenced)
{
    const float err = heard_error(hearer, kind, hearer.Position().distance_to(position), silenced);
    stat_add(Stat::s_heard_err, err, hearer.da_ai()->community);
    return make_estimate(hearer, who, position, err, source_of(kind), Know::confidence_of(err));
}
} // namespace

bool estimates_sounds(const CAI_Stalker& hearer) { return !!hearing_state(hearer); }

bool on_heard(CAI_Stalker& hearer, const IGameObject* who, u32 sound_type, const Fvector& position, Heard& heard)
{
    if (!hearing_state(hearer))
        return false;
    const IGameObject* root = who ? who->H_Root() : nullptr;
    const Noise kind = kind_of(sound_type, who, root, position);
    if (kind == Noise::count || (root && root->ID() == hearer.ID()))
        return false;

    const int community = hearer.da_ai()->community;
    Timer timer(community, true);
    const CEntityAlive* source = smart_cast<const CEntityAlive*>(root);
    const bool quiet = kind == Noise::shot && source && silenced(*source);
    if (kind == Noise::shot)
        stat_add(quiet ? Stat::s_noise_shot_sil : Stat::s_noise_shot, 1.f, community);

    // The next round of a burst (or its impact) from about the same spot: the sound entry takes the estimate this
    // burst already gave; the danger and the belief it made stay as they are.
    SenseState& state = *hearing_state(hearer);
    const bool repeating = root && (kind == Noise::shot || kind == Noise::impact);
    if (repeating)
    {
        if (const SenseState::Repeat* repeat = repeat_of(hearer, state, root->ID(), kind, position))
        {
            heard.estimate = repeat->estimate;
            heard.store = true;
            return true;
        }
    }

    heard.estimate = heard_estimate(hearer, smart_cast<const CGameObject*>(root), kind, position, quiet);
    heard.store = !!root;

    if (const u32 danger = danger_type(hearer, sound_type, source); danger != u32(CDangerObject::eDangerTypeDummy))
        Know::suspect(hearer, heard.estimate, danger, CDangerObject::eDangerPerceiveTypeSound);

    // A thrown grenade heard landing: a grenade danger at the heard spot and a warning, as for one seen (plan 2.6).
    if (const auto* grenade = smart_cast<const CGrenade*>(root); grenade && !Know::sees_now(hearer, grenade))
        Tactics::on_grenade_heard(hearer, *grenade, heard.estimate.pos);

    // An impact or an explosion is heard where it happens, not where the shooter or thrower stands.
    if (source && kind != Noise::impact && kind != Noise::explosion &&
        hearer.tfGetRelationType(source) != ALife::eRelationTypeFriend && !Know::sees_now(hearer, source))
    {
        Know::observe(hearer, source, heard.estimate);
    }
    if (repeating)
        remember_repeat(state, root->ID(), kind, position, heard.estimate);
    return true;
}

void emit_noise(const Fvector& position, float loudness, Noise kind, const CGameObject* who)
{
    if (!feature(Feature::hearing) || loudness <= 0.f || kind >= Noise::count || !_valid(position))
        return;

    const IGameObject* root = who ? who->H_Root() : nullptr;
    const CGameObject* maker = smart_cast<const CGameObject*>(root);
    const CEntityAlive* source = smart_cast<const CEntityAlive*>(root);
    Timer timer(community_of(root), true);
    const Config& c = config();
    const float radius = loudness * (kind == Noise::step || kind == Noise::landing ? c.step_range : c.noise_range);
    for (CAI_Stalker* hearer : online_npcs())
    {
        if (!hearer || (root && hearer->ID() == root->ID()) || !hearing_state(*hearer))
            continue;
        const float distance_sqr = hearer->Position().distance_to_sqr(position);
        if (distance_sqr > _sqr(radius))
            continue;
        // A mate's footsteps and reloads are expected and tell nothing.
        if (source && (hearer->tfGetRelationType(source) == ALife::eRelationTypeFriend || Know::sees_now(*hearer, source)))
            continue;
        // In silence it is heard exactly within its radius; recent loud sounds and what stands between shrink that.
        const float power = c.edge_power * _sqr(radius) / _max(distance_sqr, 1.f);
        const float threshold = hearer->memory().sound().masking_threshold();
        if (power < threshold || power * Level().Sound->get_occlusion_to(hearer->eye_matrix.c, position) < threshold)
            continue;

        const Estimate estimate = heard_estimate(*hearer, maker, kind, position, false);
        // A noise nobody can be put to is a possible enemy; a known source is judged like its sounds.
        if (!source || (hearer->is_relation_enemy(source) && !HeldFire::between(*hearer, *source)))
            Know::suspect(*hearer, estimate, CDangerObject::eDangerTypeEnemySound, CDangerObject::eDangerPerceiveTypeSound);
        if (source)
            Know::observe(*hearer, source, estimate);
    }
}

bool noise_by_name(pcstr name, Noise& result)
{
    static constexpr std::pair<pcstr, Noise> names[]{{"step", Noise::step}, {"landing", Noise::landing},
        {"reload", Noise::reload}, {"grenade_draw", Noise::grenade_draw}, {"item", Noise::item},
        {"torch_click", Noise::torch_click}, {"impact", Noise::impact}, {"voice", Noise::voice},
        {"shot", Noise::shot}, {"explosion", Noise::explosion}};

    if (!name)
        return false;
    for (const auto& [text, noise] : names)
    {
        if (!xr_strcmp(text, name))
        {
            result = noise;
            return true;
        }
    }
    return false;
}
} // namespace DaAi::Sense

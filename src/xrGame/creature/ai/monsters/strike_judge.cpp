// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/strike_judge.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/animation_blend.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_jump.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/sound_player.h"
#include "object/creature_drive.h"
#include "object/entity_alive.h"

#include <algorithm>
#include <functional>

namespace
{
// configs\engine\beast_blows.ltx
struct Judging
{
    float run_up, into_victim;
    float breast;
    float asked_before;

    void Read(const Tuning::Section& in)
    {
        in(run_up, "run_up");
        in(into_victim, "into_victim");
        in(breast, "breast");
        in(asked_before, "asked_before");
    }
};
const Tuning::Table<Judging> g_judging{"engine_beast_blow"};
} // namespace

void StrikeFollower::begin(const std::span<const strike::Strike> known)
{
    m_count = 0;
    if (!m_blend)
        return;
    m_seen = m_blend->timeCurrent;
    for (u32 index = 0; index < known.size() && m_count < most_strikes; ++index)
        if (known[index].plain() && known[index].row.motion == m_blend->motionID)
            m_lasting[m_count++] = {.index = index};
}

void StrikeFollower::go_on(const BlendRef& blend, const std::span<const strike::Strike> known)
{
    m_blend = blend;
    for (u32 n = 0; n < m_count; ++n)
    {
        m_lasting[n].placed = false;
        if (!known[m_lasting[n].index].plain())
            m_lasting[n].swing.leave(false);
    }
}

void StrikeFollower::drop()
{
    m_blend = {};
    m_count = 0;
}

void StrikeFollower::leave(const std::span<const strike::Strike> known, const CEntityAlive* const victim)
{
    for (u32 n = 0; n < m_count; ++n)
    {
        Lasting& lasting = m_lasting[n];
        const strike::Strike& stroke = known[lasting.index];
        if (lasting.swing.leave(m_seen >= stroke.moment) == strike::Verdict::Miss && victim)
            judged(stroke, *victim, false, lasting.nearest, 1.f);
    }
    m_count = 0;
}

void StrikeFollower::judge(Lasting& lasting, const strike::Strike& stroke, const float to,
    const CGameObject& beast, const CEntityAlive* const victim, std::optional<strike::Body>& body)
{
    bool touches = false;
    if (victim)
    {
        const IKinematics& model = *smart_cast<IKinematics*>(beast.Visual());
        const Fvector feet = Fvector().sub(beast.Position(), victim->Position());
        const auto open = stroke.window.part(m_seen, to);
        for (u32 n = 0; n < stroke.count; ++n)
        {
            const strike::End& end = stroke.ends[n];
            Fvector place;
            model.LL_GetTransform(end.bone).transform_tiny(place, end.at);
            beast.XFORM().transform_dir(place);
            place.add(feet);
            const Fvector before = std::exchange(lasting.places[n], place);
            if (!lasting.placed || !open)
                continue;
            if (!body)
                body.emplace(*victim);
            const float gap = strike::gap(Fvector().lerp(before, place, open->first),
                Fvector().lerp(before, place, open->second), end.thickness, *body);
            lasting.nearest = std::min(lasting.nearest, gap);
            touches |= gap <= strike::measure->tolerance;
        }
        touches = touches && lands(stroke, *victim);
    }
    lasting.placed = bool(victim);

    if (!lasting.swung && (touches || to >= stroke.moment))
    {
        lasting.swung = true;
        if (victim)
            swung(stroke);
    }
    const strike::Verdict verdict = lasting.swing.look(stroke.window, to, touches);
    if (verdict != strike::Verdict::None && victim)
        judged(stroke, *victim, verdict == strike::Verdict::Hit, lasting.nearest, to / m_blend->timeTotal);
}

void StrikeFollower::look(const BlendRef& playing, const std::span<const strike::Strike> known,
    const CGameObject& beast, const CEntityAlive* const victim, const bool leaps)
{
    if (!(playing == m_blend))
    {
        leave(known, victim);
        m_blend = playing;
        if (!leaps)
            begin(known);
    }
    if (!m_count)
        return;
    // It has faded, or another motion takes the body over: what it goes on to is shown no more.
    if (!m_blend || (m_blend->blend_state() == CBlend::eFalloff && m_blend->timeCurrent < m_blend->last()))
    {
        leave(known, victim);
        return;
    }

    const float now = m_blend->timeCurrent;
    const bool turned = now < m_seen;
    const float to = turned ? m_blend->last() : now;
    if (const u16 who = victim ? victim->ID() : u16(-1); std::exchange(m_victim, who) != who)
        for (Lasting& lasting : m_lasting)
            lasting.placed = false;

    bool lasts = false;
    std::optional<strike::Body> body;
    for (u32 n = 0; n < m_count; ++n)
    {
        const strike::Strike& stroke = known[m_lasting[n].index];
        if (m_lasting[n].swing.over() || to + g_judging->asked_before < stroke.window.opens)
            continue;
        lasts = true;
        judge(m_lasting[n], stroke, to, beast, victim, body);
    }

    m_seen = now;
    if (turned)
        for (u32 n = 0; n < m_count; ++n)
            m_lasting[n] = {.index = m_lasting[n].index};
    if (lasts && victim)
    {
        strike::ask_pose(beast);
        strike::ask_pose(*victim);
    }
}

float FlyingFront::comes(
    const CGameObject& beast, const std::span<const strike::End> ends, const CEntityAlive& victim)
{
    IKinematics* const model = smart_cast<IKinematics*>(beast.Visual());
    if (!model)
        return flt_max;
    strike::ask_pose(beast);
    strike::ask_pose(victim);

    const Fmatrix& flies = beast.XFORM();
    const strike::Body body(victim);
    const u32 count = std::min(u32(ends.size()), most_places - 1) + 1;
    const bool followed = m_victim == victim.ID() && m_count == count;
    m_victim = victim.ID();
    m_count = count;

    float nearest = flt_max;
    for (u32 n = 0; n < count; ++n)
    {
        Fvector place;
        bool front = true;
        float thickness = g_judging->breast;
        if (n + 1 == count)
            beast.Center(place);
        else
        {
            model->LL_GetTransform(ends[n].bone).transform_tiny(place, ends[n].at);
            front = place.z > 0.f;
            thickness = ends[n].thickness;
            flies.transform_tiny(place);
        }
        place.sub(victim.Position());
        const Fvector before = std::exchange(m_places[n], place);
        if (front)
            nearest = std::min(nearest, strike::gap(followed ? before : place, place, thickness, body));
    }
    return nearest;
}

void StrikeJudge::learn(CBaseMonster& object, const std::span<const strike::Row> rows)
{
    m_object = &object;
    m_strikes.clear();
    m_ends = {};
    IKinematicsAnimated* const motions = smart_cast<IKinematicsAnimated*>(object.Visual());
    IKinematics* const model = smart_cast<IKinematics*>(object.Visual());
    if (!motions || !model)
        return;

    std::shared_ptr<strike::Book> book = strike::book_of(object.cNameVisual().c_str(), *model);
    m_ends = book->ends();
    for (const strike::Row& row : rows)
        m_strikes.push_back(book->at(*motions, row));
    if (!std::ranges::contains(m_books, book))
        m_books.push_back(std::move(book));
}

void StrikeJudge::look(const BlendRef& playing)
{
    if (!m_object)
        return;
    if (!(playing == followed()))
    {
        const CControlJump* const jump = m_object->com_man().get_jump_control();
        m_leaps = jump && jump->flies();
    }
    StrikeFollower::look(playing, m_strikes, *m_object, m_object->EnemyMan.get_enemy(), m_leaps);
}

void StrikeJudge::told(const MotionID motion, const float time)
{
    if (m_leaps)
        return;
    const auto stroke = std::ranges::find_if(m_strikes, [&](const strike::Strike& known) {
        return known.row.motion == motion && known.row.time == time;
    });
    if (stroke == m_strikes.end() || stroke->plain())
        return;
    const CEntityAlive* const enemy = m_object->EnemyMan.get_enemy();
    if (!enemy)
        return;
    swung(*stroke);
    judged(*stroke, *enemy, lands(*stroke, *enemy), enemy->Position().distance_to(m_object->Position()), time);
}

float StrikeJudge::lands_within(const MotionID motion) const
{
    std::optional<float> farthest;
    for (const strike::Strike& stroke : m_strikes)
        if (stroke.row.motion == motion)
            farthest = std::max(farthest.value_or(0.f), stroke.lands_within());
    return farthest.value_or(flt_max);
}

std::optional<StrikeJudge::Over> StrikeJudge::passes_over(const CEntityAlive& victim) const
{
    if (m_leaps || !followed())
        return {};
    const MotionID motion = followed()->motionID;
    const strike::Strike* lowest = nullptr;
    for (const strike::Strike& stroke : m_strikes)
        if (stroke.row.motion == motion && stroke.plain() && (!lowest || stroke.low < lowest->low))
            lowest = &stroke;
    if (!lowest || lowest->low == flt_max ||
        victim.Position().distance_to(m_object->Position()) > lowest->touches() + g_judging->run_up)
        return {};
    const float top =
        strike::Body(victim).top() - g_judging->into_victim + victim.Position().y - m_object->Position().y;
    if (lowest->low <= top)
        return {};
    return Over{.ahead = lowest->reach, .height = lowest->low, .wanted = top};
}

std::optional<float> StrikeJudge::strikes_at(const MotionID motion) const
{
    std::optional<float> first;
    for (const strike::Strike& stroke : m_strikes)
        if (stroke.row.motion == motion)
            first = std::min(first.value_or(1.f), stroke.share);
    return first;
}

SAAParam& StrikeJudge::blow_of(const strike::Strike& stroke) const
{
    return m_object->anim().AA_GetParams(stroke.row.motion, stroke.row.time);
}

// What of the clip has touched him has struck him, on whichever side he is: the field of the table is for a clip that shows
// no strike.
bool StrikeJudge::within(const strike::Strike& stroke, const CEntityAlive& victim) const
{
    const SAAParam& blow = blow_of(stroke);
    const Fvector way = Fvector().sub(victim.Position(), m_object->Position());
    if (way.square_magnitude() > _sqr(blow.dist))
        return false;
    if (stroke.plain())
        return true;

    float my_h, my_p, h, p;
    const CreatureDrive& drive = m_object->drive();
    drive.to_level(m_object->Direction()).getHP(my_h, my_p);
    drive.to_level(way).getHP(h, p);
    return is_angle_between(h, angle_normalize(my_h + blow.foh.from_yaw), angle_normalize(my_h + blow.foh.to_yaw)) &&
        is_angle_between(p, angle_normalize(my_p + blow.foh.from_pitch), angle_normalize(my_p + blow.foh.to_pitch));
}

bool StrikeJudge::reaches(const CEntityAlive& victim) { return strike::reaches(*m_object, victim, m_found); }

bool StrikeJudge::lands(const strike::Strike& stroke, const CEntityAlive& victim)
{
    return within(stroke, victim) && reaches(victim);
}

void StrikeJudge::swung(const strike::Strike&) { m_object->sound().play(MonsterSound::eMonsterSoundAttackHit); }

void StrikeJudge::judged(
    const strike::Strike& stroke, const CEntityAlive& victim, const bool hits, const float nearest, const float share)
{
    strike::put_down(*m_object, stroke.row.motion, share, nearest, hits);
    if (hits)
    {
        SAAParam& blow = blow_of(stroke);
        m_object->HitEntity(&victim, blow.hit_power, blow.impulse, blow.impulse_dir);
    }
    m_object->MeleeChecker.on_hit_attempt(hits);
}

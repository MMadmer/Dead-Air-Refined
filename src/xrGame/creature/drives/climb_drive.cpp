// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drives/climb_drive.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/CustomMonster.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "creature/detail_path_manager.h"
#include "creature/ground_mover.h"
#include "creature/movement_manager.h"

#include "Common/world/BodyLevel.h"
#include "xrCDB/xrCDB.h"
#include "xrPhysics/IPHWorld.h"

#include <algorithm>
#include "base/ai_monster_space.h"
#include "Common/world/MotionTarget.h"
#include "object/creature_drive.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/Leap.h"
#include "creature/drives/drives_data.h"

namespace
{
// configs\engine\creature_drives.ltx; metres
struct ClimbData
{
    Fvector2 radius;
    u32 way_lost_for; // ms
    u32 leaps_again;  // ms
    u32 finds_out;    // ms
    float settles_within;
    float falls_deepest;
    float leap_every;
    float leap_saves_times;
    float leap_saves;
    float lands_within;
    xr_vector<float> lands_short_of; // of its radius
    float looks_ahead;
    float comes_to_end;
    float stands_on; // the cosine of a slope

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius", EPS_L, type_max<float>);
        in(way_lost_for, "way_lost_for");
        in(leaps_again, "leaps_again");
        in(finds_out, "finds_out");
        in(settles_within, "settles_within");
        in(falls_deepest, "falls_deepest");
        in(leap_every, "leap_every", EPS_L);
        in(leap_saves_times, "leap_saves_times");
        in(leap_saves, "leap_saves");
        in(lands_within, "lands_within");
        in(lands_short_of, "lands_short_of");
        in(looks_ahead, "looks_ahead");
        in(comes_to_end, "comes_to_end");
        in(stands_on, "stands_on");
    }
};
const Tuning::Table<ClimbData> g_climb{"engine_drives_climb"};
} // namespace

ClimbDrive::ClimbDrive(CCustomMonster& body)
    : GroundDrive(body), m_route(&body.movement().restrictions()), m_ahead(2)
{
}

CPHMovementControl& ClimbDrive::control() const { return *body.character_physics_support()->movement(); }

Nav::Foothold::Level ClimbDrive::level_in(const Fbox& box) const
{
    LevelFaces::in(*Level().ObjectSpace.GetStaticModel(), box, LevelFaces::Water::LetsThrough, m_faces);
    return m_faces;
}

Nav::Foothold::Level ClimbDrive::level_around(const Fvector& place, const float reach) const
{
    Fbox box;
    box.set(place, place);
    box.grow(reach);
    return level_in(box);
}

bool ClimbDrive::level_bears()
{
    const Nav::SurfacePlace& now = m_body.now();
    const u32 level = Level().ObjectSpace.GetStaticModel()->terrain_serial();
    if (m_borne && m_borne->level == level && m_borne->place.position.similar(now.position) &&
        m_borne->place.up.similar(now.up))
        return true;
    m_borne.reset();
    if (!Nav::Foothold::bears(level_around(now.position, 2.f * m_radius), now, m_radius))
        return false;
    m_borne = {now, level};
    return true;
}

void ClimbDrive::load(const pcstr section)
{
    const auto number = [section](pcstr key, const float usual) {
        return std::max(pSettings->read_if_exists<float>(section, key, usual), 0.f);
    };
    const Fbox& standing = control().Boxes()[0];
    m_radius = std::clamp(number("climb_radius", (standing.vMax.y - standing.vMin.y) / 2.f),
        g_climb->radius.x, g_climb->radius.y);
    m_taste.wall = number("climb_wall", m_taste.wall);
    m_taste.ceiling = number("climb_ceiling", m_taste.ceiling);
    m_taste.edge = number("climb_edge", m_taste.edge);
    m_taste.drop = number("climb_drop", m_taste.drop);
    m_taste.by_choice = pSettings->read_if_exists<bool>(section, "climb_by_choice", false);
    m_leap = number("climb_leap", 0.f);
}

void ClimbDrive::reinit()
{
    gone();
    m_body.put({body.Position()});
    GroundDrive::reinit();
}

void ClimbDrive::spawned()
{
    if (body.g_Alive())
        settle();
}

void ClimbDrive::enter()
{
    control().SetPosition(body.Position());
    control().CreateCharacter();
    settle();
}

void ClimbDrive::leave()
{
    gone();
    // Whoever moves it next has it on its feet.
    CPHMovementControl& control = this->control();
    control.DisableCharacter();
    control.SetLocomotion(Locomotion::Walk, {0.f, 1.f, 0.f});
    control.DestroyCharacter();
}

void ClimbDrive::placed()
{
    if (body.g_Alive())
        settle();
}

void ClimbDrive::gone() { m_route.stop(); }

void ClimbDrive::settle()
{
    const float reach = g_climb->settles_within;
    m_route.stop();
    m_turned = 0.f;
    const Fvector here = body.Position();
    const std::optional<Nav::SurfacePlace> found =
        Nav::Foothold::nearest(level_around(here, reach + 2.f * m_radius), here, reach, m_radius);
    m_body.put(found.value_or(Nav::SurfacePlace{here}));
    body.Position() = m_body.now().position;

    CPHMovementControl& control = this->control();
    if (!control.CharacterExist())
        return;
    control.DisableCharacter();
    control.SetLocomotion(locomotion(), m_body.now().up);
    control.LeadTo(m_body.now().position);
    if (!found)
        ask_physics();
}

// Something that moves by itself may bear it, or nothing at all: then it falls.
void ClimbDrive::ask_physics()
{
    control().EnableCharacter();
    m_asks_physics_until = Device.dwTimeGlobal + g_climb->finds_out;
}

void ClimbDrive::let_go()
{
    const float deepest = g_climb->falls_deepest;
    const Nav::SurfacePlace& from = m_body.now();
    Fbox under;
    under.set(from.position, from.position);
    under.vMin.y -= deepest;
    under.grow(2.f * m_radius);
    const std::optional<Nav::SurfacePlace> to = Nav::Foothold::below(level_in(under), from, m_radius, deepest);
    if (!to)
    {
        control().SetLocomotion(Locomotion::Walk, from.up);
        ask_physics();
        return;
    }
    m_body.leap(Nav::Leap::fall(from, *to, physics_world()->Gravity()));
}

void ClimbDrive::update()
{
    GroundDrive::update();

    CPHMovementControl& control = this->control();
    const bool alone = control.CharacterExist() && !control.IsCharacterEnabled();
    if (alone && !m_body.in_air() && !borne_by_physics() && !level_bears())
        ask_physics();
    if (falls())
        return;
    if (body.movement().goes_along_path())
        find_way();
    else if (Device.dwTimeGlobal - m_had_way > g_climb->way_lost_for)
        m_route.stop();
}

void ClimbDrive::find_way()
{
    const Nav::PathPoint& end = body.movement().detail().path().back();
    m_route.go(body, m_radius, m_body.lands(), {end.position}, m_taste);
    if (m_route.leads_nowhere())
        leads_nowhere_to(end.vertex_id);
    else if (m_leap > 0.f && !m_body.in_air() && Device.dwTimeGlobal > m_leaps_after)
        cut_short();
}

void ClimbDrive::cut_short()
{
    const float piece = g_climb->leap_every;
    const float times = g_climb->leap_saves_times;
    m_leaps_after = Device.dwTimeGlobal + g_climb->leaps_again;

    const Fvector& here = m_body.now().position;
    float behind = 0.f, saves = g_climb->leap_saves;
    std::optional<Fvector> best;
    Fvector last = here;
    for (const Nav::PathPoint& point : m_route.ahead())
    {
        const Fvector way = Fvector().sub(point.position, last);
        const float length = way.magnitude();
        for (float along = std::min(piece, length); length > EPS_L; along = std::min(along + piece, length))
        {
            const Fvector place = Fvector().mad(last, way, along / length);
            const float flies = here.distance_to(place), crawls = behind + along;
            if (flies <= m_leap && crawls - times * flies > saves)
            {
                saves = crawls - times * flies;
                best = place;
            }
            if (along >= length)
                break;
        }
        behind += length;
        last = point.position;
    }
    if (!best)
        return;
    if (const std::optional<Nav::Leap> there = leap_to(*best, 1.f))
        leap(*there);
}

Fvector ClimbDrive::follow(const float dt)
{
    CMovementManager& way = body.movement();
    const Nav::SurfacePlace& now = m_body.now();
    m_turned = 0.f;
    if (dt < EPS || !control().CharacterExist())
    {
        m_body.rest();
        return now.position;
    }

    std::optional<MotionTarget> target;
    if (!m_body.in_air() && !falls() && Device.dwTimeGlobal >= m_asks_physics_until && way.goes_along_path())
    {
        const float pace = way.old_desirable_speed();
        m_had_way = Device.dwTimeGlobal;
        target = m_route.step(now.position, pace * dt, pace);
        if (target && target->mode == Locomotion::Forced)
        {
            let_go();
            target.reset();
        }
    }
    way.set_speed(0.f);
    if (m_body.in_air())
        fly(dt);
    else
        crawl(target, dt);
    m_turned = m_body.turned() + control().SupportTurn() * dt;
    return now.position;
}

void ClimbDrive::fly(const float dt)
{
    m_body.fly(dt);
    const Nav::SurfacePlace& now = m_body.now();
    control().SetLocomotion(locomotion(), now.up);
    CGroundMover(body, control(), m_ahead, m_passed, m_near).carry(now.position, m_body.velocity());
}

void ClimbDrive::crawl(const std::optional<MotionTarget>& target, const float dt)
{
    const Nav::SurfacePlace now = m_body.now();
    const Fvector motion = target ? Fvector().sub(target->point, now.position) : Fvector{};
    const float length = motion.magnitude();
    const bool goes = length > EPS_S;

    const Fvector ahead = Fvector(goes ? motion : body.Direction()).normalize();
    m_passed = 0;
    m_ahead[0] = {now.position};
    m_ahead[1] = {Fvector().mad(now.position, ahead, std::max(length, g_climb->looks_ahead))};
    CGroundMover mover(body, control(), m_ahead, m_passed, m_near);
    Nav::SurfacePlace to{{}, target ? target->up : now.up};
    if (goes)
    {
        MotionTarget held = *target;
        // Down from a wall it holds on until it stands.
        if (held.mode == Locomotion::Walk)
            held.mode = locomotion();
        to.position = mover.move({now.position, motion, length, length}, held, dt);
    }
    else
        to.position = mover.stand();
    // Among others, on what moves and as it falls it goes by the steps of the physics, which finds what is up there.
    if (control().IsCharacterEnabled())
        to.up = control().Frame().up;
    m_body.go(to, dt);
    if (!target)
        return;

    CMovementManager& way = body.movement();
    way.set_speed(g_drives->shown(target->speed, m_body.velocity().magnitude()));
    if (target->last && to.position.distance_to(target->point) < g_climb->comes_to_end)
    {
        CDetailPathManager& line = way.detail();
        const u32 passed = line.passed_point();
        line.passed_point() = u32(line.path().size()) - 1;
        way.on_travel_point_change(passed);
    }
}

bool ClimbDrive::stands() const { return m_body.now().up.y > g_climb->stands_on; }

Locomotion ClimbDrive::locomotion() const
{
    return m_body.in_air() ? Locomotion::Forced : stands() ? Locomotion::Walk : Locomotion::Surface;
}

bool ClimbDrive::falls() const
{
    return control().IsCharacterEnabled() && control().Environment() == peInAir;
}

bool ClimbDrive::borne_by_physics() const
{
    return control().CharacterExist() && control().Frame().support != SupportKind::None;
}

Fmatrix ClimbDrive::looking(const float yaw, const float pitch) const
{
    return Fmatrix().mul_43(BodyLevel::axes(m_body.now().up), GroundDrive::looking(yaw, pitch));
}

Fvector ClimbDrive::to_level(const Fvector& direction) const { return BodyLevel::to_level(m_body.now().up, direction); }
Fvector ClimbDrive::from_level(const Fvector& direction) const
{
    return BodyLevel::from_level(m_body.now().up, direction);
}

void ClimbDrive::stand(const Fvector& place, float, const float pitch)
{
    // The yaw it is seen to have comes from levels it has left by now.
    body.XFORM() = looking(body.movement().m_body.current.yaw - m_turned, pitch);
    body.Position() = place;
}

BodyFrame ClimbDrive::frame() const
{
    BodyFrame frame;
    if (borne_by_physics())
        frame = control().Frame();
    frame.up = m_body.now().up;
    frame.velocity = m_body.velocity();
    frame.support = m_body.in_air() || falls() ? SupportKind::None :
        stands()                               ? SupportKind::Ground :
                                                 SupportKind::Surface;
    return headed(frame);
}

bool ClimbDrive::goes_to(Fvector& direction) const
{
    if (m_body.velocity().magnitude() < EPS_L)
        return false;
    direction.normalize(m_body.velocity());
    return true;
}

std::optional<Nav::Leap> ClimbDrive::leap_to(const Fvector& target, const float times) const
{
    const float reach = g_climb->lands_within;
    if (m_body.in_air() || falls())
        return {};
    const Nav::SurfacePlace& from = m_body.now();
    const Fvector back = Fvector().sub(from.position, target).normalize_safe();
    // Short of it where there is no room at the place itself, as beside a wall.
    for (const float short_of : g_climb->lands_short_of)
    {
        const Fvector point = Fvector().mad(target, back, short_of * m_radius);
        const std::optional<Nav::SurfacePlace> to =
            Nav::Foothold::nearest(level_around(point, reach + 2.f * m_radius), point, reach, m_radius);
        if (!to)
            continue;
        const std::optional<Nav::Leap> least = Nav::Leap::least(from, *to, physics_world()->Gravity());
        if (!least)
            continue;
        const Nav::Leap thrown = least->hastened(times);
        if (Nav::Foothold::lets_through(level_in(Nav::Foothold::box_of(thrown, m_radius)), thrown, m_radius))
            return thrown;
    }
    return {};
}

void ClimbDrive::leap(const Nav::Leap& leap)
{
    // Its way goes on from where it lands.
    m_route.stop();
    m_body.leap(leap);
}

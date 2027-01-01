// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a character stands at: how that holds it, bears it, hurts it and what it is made of.
#include "StdAfx.h"
#include "PHCharacter.h"

#include "IPhysicsShellHolder.h"
#include "PHLadder.h"
#include "PHWorld.h"
#include "ph_ice.h"
#include "Include/xrRender/Kinematics.h"
#include "Solver/SolverWalker.h"
#include "Solver/SolverWorld.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Animation/Bone.hpp"

namespace
{
// configs\engine\on_feet.ltx
struct OnFeetContacts
{
    float bearing_mass, head_edge, parted, standing_grip, fall_grip;
    float looks_over, looks_under, looks_again;

    void Read(const Tuning::Section& in)
    {
        in(bearing_mass, "bearing_mass", 0.f);
        in(head_edge, "head_edge", 0.f);
        in(parted, "parted", 0.f);
        in(standing_grip, "standing_grip", 0.f);
        in(fall_grip, "fall_grip", 0.f);
        in(looks_over, "looks_over", 0.f);
        in(looks_under, "looks_under", 0.f);
        in(looks_again, "looks_again", 0.f);
    }
};
const Tuning::Table<OnFeetContacts> g_on_feet_contacts{"engine_on_feet_contacts"};

constexpr u32 hold_passes = 8;

bool has_flag(const SGameMtl* material, u32 flag) { return material && material->Flags.test(flag); }

// The material of the character's own object, or one that stands in its way alone, is not what it stands on.
bool only_an_obstacle(u16 material) { return has_flag(GMLib.GetMaterialByIdx(material), SGameMtl::flActorObstacle); }

bool material_of(const collide::rq_result& hit, const Fvector& at, u16& material)
{
    if (!hit.O)
    {
        const CDB::TRI& triangle = ph_world->ObjectSpace().GetStaticTris()[hit.element];
        // The season's ice over the water: the steps sound of it.
        material = ph_contact_material(u16(triangle.face.material), &at.x, 0.f);
        return !only_an_obstacle(material);
    }
    IPhysicsShellHolder* const holder = ph_world->Objects().Holder(*hit.O);
    IKinematics* const model = holder ? holder->ObjectKinematics() : nullptr;
    if (!model)
        return false;
    material = model->LL_GetData(u16(hit.element)).game_mtl_idx;
    return true;
}
} // namespace

void CPHCharacter::ForgetContacts()
{
    m_held.clear();
    m_contact = m_ground_found = m_wall_found = false;
    m_friction = 0.f;
    m_material_open = true;
    m_slow = 0.f;
    m_out = {};
}

void CPHCharacter::LookAround()
{
    ForgetContacts();
    if (!m_contacts.rules.ghost)
        m_walker->look();
    FindContacts();
    // It does not rub against a free body before the solver has told of their blow: that would turn the body under it.
    for (Contact& contact : m_held)
        if (contact.loose)
            contact.friction = 0.f;
}

CPHCharacter::Zone CPHCharacter::ZoneOf(const Fvector& point) const
{
    const float height = m_frame.height(Fvector().sub(point, m_center));
    return height <= 0.f ? Zone::foot : height > m_trunk - g_on_feet_contacts->head_edge ? Zone::head : Zone::trunk;
}

CPHCharacter::Contact CPHCharacter::ContactWith(const Solver::Touch& touch, bool first) const
{
    const Solver::Touch::Side& side = first ? touch.second : touch.first;
    Contact contact;
    contact.point = touch.point;
    contact.normal = first ? touch.normal : Fvector().invert(touch.normal);
    contact.material = side.material;
    contact.zone = ZoneOf(touch.point);
    const SGameMtl* const own = GMLib.GetMaterialByIdx(m_material);
    const SGameMtl* const other = GMLib.GetMaterialByIdx(side.material);
    contact.friction = (own ? own->fPHFriction : 1.f) * (other ? other->fPHFriction : 1.f);
    return contact;
}

// `own` and `other` are speeds along the normal, that is, away from what it has met.
void CPHCharacter::Struck(
    const Contact& contact, float own, float other, float other_mass, IPhysicsShellHolder* holder)
{
    CPHCharacterDamage::Blow blow{.point = contact.point, .normal = contact.normal, .own = own, .own_mass = m_mass,
        .other = other, .other_mass = other_mass, .material = GMLib.GetMaterialByIdx(contact.material),
        .holder = holder};
    if (contact.other == Other::level)
    {
        // The level hurts those who fall: the others are led over it.
        if (IsActor())
            m_damage.TakeStanding(blow);
        return;
    }
    // What bears both of them hurts neither.
    const float borne = m_support.velocity.dotproduct(contact.normal);
    blow.own -= borne;
    blow.other -= borne;
    m_damage.TakeMoving(blow);
}

void CPHCharacter::Meet(const Solver::Touch& touch)
{
    if (!touch.held)
        return;
    const bool first = touch.first.body == m_presence;
    const Solver::Touch::Side& own = first ? touch.first : touch.second;
    const Solver::Touch::Side& side = first ? touch.second : touch.first;
    const SPHContactOwner* const owner = static_cast<const SPHContactOwner*>(Bodies().owner(side.body));
    const Solver::Motion motion = Bodies().motion(side.body);

    Contact contact = ContactWith(touch, first);
    contact.other = owner && owner->character ? Other::character :
        motion == Solver::Motion::still       ? Other::level :
                                                Other::body;

    Struck(contact, -own.comes, side.comes, Bodies().mass(side.body), owner ? owner->holder : nullptr);

    // What stands or is led the character meets on its own way.
    if (motion != Solver::Motion::free)
        return;
    if (!m_active)
        Enable();
    contact.body = side.body;
    contact.loose = true;
    m_met.push_back(contact);
}

void CPHCharacter::Found(const Solver::Touch& touch)
{
    const Solver::Touch::Side& side = touch.second;
    const SPHContactOwner* const owner =
        side.body == nobody ? nullptr : static_cast<const SPHContactOwner*>(Bodies().owner(side.body));
    if (side.body == nobody)
        if (ContactCallbackFun* const listener = ph_world->default_character_contact_shotmark())
            ph_world->contact_events().add(listener,
                SPHLevelContact{.triangle = ph_world->ObjectSpace().GetStaticTris() + touch.triangle,
                    .body = {.shape = true, .holder = m_contacts.holder, .character = this,
                        .material = GMLib.GetMaterialByIdx(m_material), .material_idx = m_material},
                    .point = touch.point, .normal = touch.normal, .depth = touch.depth, .impact = touch.first.impact});

    SlowedBy(side.material, touch.normal);
    if (!touch.held)
    {
        if (has_flag(GMLib.GetMaterialByIdx(side.material), SGameMtl::flPassable))
            StepsOn(side.material, m_foot_material);
        return;
    }

    Contact contact = ContactWith(touch, true);
    const Solver::Motion motion = side.body == nobody ? Solver::Motion::still : Bodies().motion(side.body);
    if (motion != Solver::Motion::still)
    {
        contact.other = Other::body;
        contact.body = side.body;
        contact.velocity = Bodies().velocity_at(side.body, touch.point);
    }
    contact.loose = motion == Solver::Motion::free;
    if (!contact.loose) // of the blow of the others the solver tells
        Struck(contact, m_frame.velocity.dotproduct(contact.normal), contact.velocity.dotproduct(contact.normal),
            contact.body == nobody ? 0.f : Bodies().mass(side.body), owner ? owner->holder : nullptr);
    m_held.push_back(contact);
}

void CPHCharacter::FindContacts()
{
    m_injurious_material = GAMEMTL_NONE_IDX;
    if (!m_contacts.rules.ghost)
    {
        const std::span<const Solver::Touch> touches = m_walker->touches();
        // The triangle under the foot.
        float highest = -flt_max;
        for (const Solver::Touch& touch : touches)
            if (const float slope = m_frame.height(touch.normal);
                touch.second.body == nobody && slope > highest && ZoneOf(touch.point) == Zone::foot)
            {
                highest = slope;
                m_foot_material = touch.second.material;
            }
        for (const Solver::Touch& touch : touches)
            Found(touch);
        // In the hands of a ladder everything it touches holds it.
        if (m_control && (m_ladder.GettingOver() || (!touches.empty() && m_ladder.ClimbingState())))
            m_contact = true;
        // They are told of as the step found them: one it has jumped off is behind it.
        for (const Contact& contact : m_met)
        {
            const Fvector other = Bodies().velocity_at(contact.body, contact.point);
            if (Fvector().sub(m_frame.velocity, other).dotproduct(contact.normal) > g_on_feet_contacts->parted)
                continue;
            SlowedBy(contact.material, contact.normal);
            m_held.push_back(contact);
        }
        FindLadders();
        Judge();
    }
    m_met.clear();
    if (m_injurious_material == GAMEMTL_NONE_IDX &&
        has_flag(GMLib.GetMaterialByIdx(LastMaterialIDX()), SGameMtl::flInjurious))
        m_injurious_material = LastMaterialIDX();
}

void CPHCharacter::FindLadders()
{
    const Fbox bounds = Bounds();
    for (CPHLadder* const ladder : ph_world->Ladders())
    {
        if (!ladder->Near(bounds))
            continue;
        m_ladder.SetElevator(&ladder->Climable());
        Solver::Touch front;
        float depth;
        if (m_ladder.GettingOver() || !ladder->Holds(*this, front.normal, depth))
            continue;
        front.second.material = ladder->Material();
        front.point.mad(m_center, front.normal, -m_radius);
        const Contact contact = ContactWith(front, true);
        Struck(contact, m_frame.velocity.dotproduct(contact.normal), 0.f, 0.f, nullptr);
        m_held.push_back(contact);
        m_out.mad(front.normal, std::max(depth, 0.f));
    }
}

CPHCharacter::Support CPHCharacter::BearingOf(const Contact& contact) const
{
    if (contact.other != Other::body)
        return {};
    const Solver::World& bodies = Bodies();
    if (bodies.motion(contact.body) == Solver::Motion::free &&
        bodies.mass(contact.body) < m_mass * g_on_feet_contacts->bearing_mass)
        return {};
    return {.body = contact.body, .velocity = bodies.velocity_at(contact.body, contact.point),
        .turn = -bodies.turning(contact.body).dotproduct(m_frame.up)};
}

// The ground is what looks up the most. The friction of the character with each of the others is by the greatest there
// is between them, and there is none while it goes by its own will.
void CPHCharacter::Judge()
{
    if (m_held.empty())
        return;
    m_contact = true;
    m_met_control |= m_lost_control; // in the same step as the blow of it
    const bool head = std::ranges::any_of(m_held, [](const Contact& c) { return c.zone == Zone::head; });
    for (const Contact& contact : m_held)
    {
        m_friction = std::max(m_friction, head || contact.other != Other::level ? 1.f : contact.friction);
        const bool foot = contact.zone == Zone::foot;
        StepsOn(contact.material, foot && contact.other != Other::level ? contact.material : m_foot_material);
    }

    const bool climbs = m_control && m_ladder.ClimbingState();
    float highest = -flt_max;
    for (Contact& contact : m_held)
    {
        const float slope = m_frame.height(contact.normal);
        const bool foot = contact.zone == Zone::foot;
        // Something over the lower half of the foot is neither ground nor wall.
        if (!foot || slope >= 0.f)
        {
            if (slope > highest)
            {
                highest = slope;
                m_ground_normal = contact.normal;
                m_ground = BearingOf(contact);
                m_ground_found = true;
            }
            m_wall_found |= IsActor() || contact.other != Other::character;
        }

        const OnFeetSlopes& slopes = *g_on_feet_slopes;
        const bool slides = slope > slopes.wall && slope <= (Slips() ? slopes.firm : slopes.climbs);
        if (climbs || contact.zone == Zone::head || (m_control && !slides))
            contact.friction = 0.f;
        else
            contact.friction *= m_control || Slips() ? m_friction : m_friction * g_on_feet_contacts->standing_grip;
        // A fall pressed against a wall is braked by it, under the will of the character too.
        if (!m_on_ground && !foot && contact.other == Other::level)
            if (const SGameMtl* const material = GMLib.GetMaterialByIdx(contact.material))
                contact.friction =
                    std::max(contact.friction, material->fPHFriction * g_on_feet_contacts->fall_grip);
        if (!IsActor() && (m_control || m_lost_control || m_jumping))
            contact.friction = 0.f;
    }
}

// What it stands at takes from the velocity what goes into it, and from the rest by the friction. Impulses are by a
// unit of mass.
void CPHCharacter::Hold(Fvector& velocity)
{
    Solver::World& bodies = Bodies();
    std::erase_if(m_held, [&](const Contact& c) { return c.body != nobody && !bodies.has(c.body); });
    for (Contact& contact : m_held)
        if (contact.body != nobody)
            contact.velocity = bodies.velocity_at(contact.body, contact.point);

    for (u32 pass = 0; pass < hold_passes; ++pass)
        for (Contact& contact : m_held)
        {
            if (contact.loose)
                continue;
            const Fvector& normal = contact.normal;
            const float leaves = Fvector().sub(velocity, contact.velocity).dotproduct(normal);
            const float pressed = std::max(0.f, contact.pressed - leaves);
            velocity.mad(normal, pressed - contact.pressed);
            contact.pressed = pressed;
            if (contact.friction <= 0.f)
                continue;
            Fvector along = Fvector().sub(velocity, contact.velocity);
            along.mad(normal, -along.dotproduct(normal));
            Fvector rubbed = Fvector().sub(contact.rubbed, along);
            const float most = contact.friction * pressed;
            if (const float size = rubbed.magnitude(); size > most)
                rubbed.mul(most / size);
            velocity.add(rubbed).sub(contact.rubbed);
            contact.rubbed = rubbed;
        }

    // Free bodies are held apart from it by the solver, which knows no friction of a character. However many points it
    // stands at, its weight rests on them once.
    Fvector stopped = velocity; // by them, as the solver will have it
    for (const Contact& contact : m_held)
    {
        if (!contact.loose || contact.other == Other::character)
            continue;
        const Fvector& normal = contact.normal;
        const float comes = Fvector().sub(contact.velocity, stopped).dotproduct(normal);
        if (comes <= 0.f)
            continue;
        stopped.mad(normal, comes);
        Fvector along = Fvector().sub(velocity, contact.velocity);
        along.mad(normal, -along.dotproduct(normal));
        const float slides = along.magnitude();
        if (contact.friction <= 0.f || fis_zero(slides))
            continue;
        const float mass = bodies.mass(contact.body);
        const Fvector change =
            Fvector().mul(along, -std::min(mass / (mass + m_mass), contact.friction * comes / slides));
        velocity.add(change);
        stopped.add(change);
        constexpr float felt = 1.0e-3f; // m/s
        if (change.magnitude() > felt)
            bodies.push(contact.body, Fvector().mul(change, -m_mass), contact.point);
    }
}

// The feet report what lets them through before what holds them: a man who wades steps on water, not on the bed.
void CPHCharacter::StepsOn(u16 contact_material, u16 foot_material)
{
    if (m_ladder.UpdateMaterial(*m_last_material))
        return;
    if (!m_material_open && has_flag(GMLib.GetMaterialByIdx(LastMaterialIDX()), SGameMtl::flPassable))
        return;
    m_material_open = false;
    // Where the season's ice lies over the water they are on the ice.
    contact_material = ph_foot_material(contact_material, m_frame.position);
    const SGameMtl* const material = GMLib.GetMaterialByIdx(contact_material);
    if (!material)
        return;
    if (!has_flag(material, SGameMtl::flPassable))
        *m_last_material = ph_foot_material(foot_material, m_frame.position);
    else
    {
        if (has_flag(material, SGameMtl::flInjurious))
            m_injurious_material = contact_material;
        *m_last_material = contact_material;
    }
}

void CPHCharacter::SlowedBy(u16 material_idx, const Fvector& normal)
{
    const SGameMtl* const material = GMLib.GetMaterialByIdx(material_idx);
    if (!has_flag(material, SGameMtl::flSlowDown))
        return;
    if (m_slow <= 0.f)
        m_slow_normal = has_flag(material, SGameMtl::flPassable) ? Fvector{} : normal;
    m_slow = std::max(m_slow, 1.f - material->fFlotationFactor);
}

void CPHCharacter::SlowDown()
{
    if (m_slow <= 0.f)
        return;
    const float mire = g_free_bodies->mire;
    const Fvector& velocity = m_frame.velocity;
    const float by_speed = std::min(velocity.magnitude() * mire * m_slow * m_slow, m_mass / fixed_step);
    // What it goes over holds its way along, not its weight.
    const Fvector along = Fvector().mad(velocity, m_slow_normal, -velocity.dotproduct(m_slow_normal));
    m_force.mad(along, -by_speed);
}

void CPHCharacter::update_last_material()
{
    // The foot of the actor says itself what it stands on.
    if (IsActor() && !only_an_obstacle(LastMaterialIDX()))
        return;
    const OnFeetContacts& looks = *g_on_feet_contacts;
    const Fvector& up = m_frame.up;
    const Fvector from = Fvector().mad(m_frame.position, up, looks.looks_over);
    if (m_picked_material != GAMEMTL_NONE_IDX && from.similar(m_picked_at, looks.looks_again))
    {
        *m_last_material = m_picked_material;
        return;
    }

    IGameObject* const own = PhysicsRefObject() ? PhysicsRefObject()->IObject() : nullptr;
    const Fvector down = Fvector().invert(up);
    Fvector at = Fvector().mad(from, up, EPS_L);
    float range = looks.looks_over + looks.looks_under;
    collide::rq_result hit;
    while (range > EPS_L && ph_world->ObjectSpace().RayPick(at, down, range, collide::rqtBoth, hit, own))
    {
        at.mad(down, hit.range);
        if (u16 material; material_of(hit, at, material))
        {
            *m_last_material = m_picked_material = material;
            m_picked_at = from;
            return;
        }
        at.mad(down, EPS_L);
        range -= hit.range + EPS_L;
    }
}

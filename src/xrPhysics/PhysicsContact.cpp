// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "ExtendedGeom.h"
#include "Geometry.h"
#include "CalculateTriangle.h"
#include "MathUtilsOde.h"
#include "PHCharacterBase.h"
#include "PhysicsShell.h"
#include "IPhysicsShellHolder.h"
#include "Physics.h"

namespace
{
SPHContactSide contact_side(const dxGeomUserData* data, u16 material_idx)
{
    SPHContactSide side;
    side.material = GMLib.GetMaterialByIdx(material_idx);
    side.material_idx = material_idx;
    if (!data)
        return side;
    side.shape = true;
    side.holder = data->ph_ref_object;
    if (data->ph_object && data->ph_object->CastType() == CPHObject::tpCharacter)
        side.character = static_cast<CPHCharacterBase*>(data->ph_object);
    side.bone = data->bone_id;
    return side;
}

// Where the middle of a shape was when it met the other one. A traced shape has moved on since then and may be behind a
// triangle; it is brought back to it along its way.
Fvector middle_met(dGeomID geom, const dxGeomUserData& data, bool level)
{
    Fvector middle = cast_fv(dGeomGetPosition(geom));
    if (!data.ph_object || !data.ph_object->IsRayMotion())
        return middle;
    if (data.last_pos[0] != -dInfinity)
        middle = cast_fv(data.last_pos);
    const dBodyID body = dGeomGetBody(geom);
    if (!level || !data.pushing_neg || !body)
        return middle;
    Fvector way = cast_fv(dBodyGetLinearVel(body));
    if (way.square_magnitude() <= EPS)
        return middle;
    Triangle triangle;
    CalculateTriangle(data.neg_tri, geom, triangle, inl_ph_world().ObjectSpace().GetStaticVerts());
    way.normalize();
    const float cosine = way.dotproduct(cast_fv(triangle.norm));
    if (!fis_zero(cosine))
        middle.mad(way, -triangle.dist / cosine * 1.1f);
    return middle;
}

// Connects a contact to one of its bodies alone: the other one stands for it like the level.
void hold_alone(dContact& contact, bool first)
{
    const dBodyID body = dGeomGetBody(first ? contact.geom.g1 : contact.geom.g2);
    VERIFY(body);
    const dJointID joint = dJointCreateContact(nullptr, ContactGroup, &contact);
    // A body belongs to the island of its object, joined with others for the step.
    static_cast<CPHIsland*>(body->world)->DActiveIsland()->ConnectJoint(joint);
    dJointAttach(joint, first ? body : nullptr, first ? nullptr : body);
}

// A contact of the solver as its first or its second shape sees it.
class CContactOfShape final : public SPHContact
{
    dContact& m_contact;
    const bool m_first;

    dGeomID OwnGeom() const { return m_first ? m_contact.geom.g1 : m_contact.geom.g2; }
    dGeomID OtherGeom() const { return m_first ? m_contact.geom.g2 : m_contact.geom.g1; }

public:
    CContactOfShape(dContact& c, bool first, u16 material_idx_1, u16 material_idx_2) : m_contact(c), m_first(first)
    {
        own = contact_side(retrieveGeomUserData(OwnGeom()), first ? material_idx_1 : material_idx_2);
        other = contact_side(retrieveGeomUserData(OtherGeom()), first ? material_idx_2 : material_idx_1);
        point.set(cast_fv(c.geom.pos));
        normal.set(cast_fv(c.geom.normal));
        if (!first)
            normal.invert();
        depth = c.geom.depth;
        friction = c.surface.mu;
        softness = c.surface.soft_cfm;
        correction = c.surface.soft_erp;
    }

    // Gives the solver what the callbacks have decided.
    void Apply(bool& do_collide)
    {
        m_contact.geom.depth = depth;
        m_contact.surface.mu = friction;
        m_contact.surface.soft_cfm = softness;
        m_contact.surface.soft_erp = correction;
        if (push != 0.f)
        {
            Push(OwnGeom(), push);
            Push(OtherGeom(), -push);
            Wake(own.holder);
            Wake(other.holder);
            do_collide = false;
        }
        if (do_collide && response != respBoth)
        {
            hold_alone(m_contact, m_first);
            do_collide = false;
        }
    }

private:
    void Push(dGeomID geom, float force) const
    {
        if (const dBodyID body = dGeomGetBody(geom))
            dBodyAddForce(body, normal.x * force, normal.y * force, normal.z * force);
    }

    static void Wake(IPhysicsShellHolder* holder)
    {
        CPhysicsShell* shell = holder ? holder->ObjectPPhysicsShell() : nullptr;
        if (shell)
            shell->Enable();
    }
};

// Characters and the shapes of a placement have no rules but what follows from whose they are.
SPHContactRules contact_rules(const dxGeomUserData* data)
{
    if (data && data->contacts)
        return data->contacts->rules;
    SPHContactRules rules;
    rules.owner = data ? data->ph_ref_object : nullptr;
    rules.held_by_doors = rules.owner && data->ph_ref_object->IsActor();
    return rules;
}

void keep_contact_event(const dContact& c, bool first, u16 material_idx_1, u16 material_idx_2)
{
    const dGeomID own = first ? c.geom.g1 : c.geom.g2;
    const dGeomID other = first ? c.geom.g2 : c.geom.g1;
    const dxGeomUserData* data = retrieveGeomUserData(own);
    if (!data || !data->contacts || data->contacts->listeners.empty())
        return;
    const dxGeomUserData* other_data = retrieveGeomUserData(other);
    const dBodyID other_body = dGeomGetBody(other);
    SPHContactEvent contact;
    contact.own = contact_side(data, first ? material_idx_1 : material_idx_2);
    contact.other = contact_side(other_data, first ? material_idx_2 : material_idx_1);
    contact.point.set(cast_fv(c.geom.pos));
    contact.normal.set(cast_fv(c.geom.normal));
    if (!first)
        contact.normal.invert();
    contact.depth = c.geom.depth;
    contact.energy = E_NL(dGeomGetBody(c.geom.g1), dGeomGetBody(c.geom.g2), c.geom.normal);
    contact.other_energy = other_body ? E_NlS(other_body, c.geom.normal, first ? -1.f : 1.f) : 0.f;
    contact.own_middle = middle_met(own, *data, !other_data);
    for (ContactEventFun* listener : data->contacts->listeners)
        inl_ph_world().contact_events().add(listener, contact);
}
} // namespace

void apply_contact_rules(dContact& c, u16 material_idx_1, u16 material_idx_2, bool& do_collide)
{
    const SPHContactRules rules_1 = contact_rules(retrieveGeomUserData(c.geom.g1));
    const SPHContactRules rules_2 = contact_rules(retrieveGeomUserData(c.geom.g2));
    if (pass_by(rules_1, rules_2))
    {
        do_collide = false;
        return;
    }
    c.surface.mu *= rules_1.grip * rules_2.grip;
    const auto stops_actor = [](u16 material) {
        return GMLib.GetMaterialByIdx(material)->Flags.test(SGameMtl::flActorObstacle);
    };
    if (rules_1.all_obstacles || rules_2.all_obstacles ||
        ((rules_1.actor_obstacles || rules_2.actor_obstacles) &&
            (stops_actor(material_idx_1) || stops_actor(material_idx_2))))
        do_collide = true;
    if (rules_1.ghost || rules_2.ghost)
        do_collide = false;
    keep_contact_event(c, false, material_idx_1, material_idx_2);
    keep_contact_event(c, true, material_idx_1, material_idx_2);
    if (do_collide && rules_1.others_stand != rules_2.others_stand)
    {
        hold_alone(c, rules_1.others_stand);
        do_collide = false;
    }
}

void call_contact_callbacks(dContact& c, bool first, u16 material_idx_1, u16 material_idx_2, bool& do_collide)
{
    const dxGeomUserData* data = retrieveGeomUserData(first ? c.geom.g1 : c.geom.g2);
    if (!data || !data->object_callbacks)
        return;
    CContactOfShape contact(c, first, material_idx_1, material_idx_2);
    data->object_callbacks->Call(do_collide, contact);
    contact.Apply(do_collide);
}

void call_level_contact_callback(dGeomID shape, CDB::TRI* triangle, const dContactGeom& c)
{
    const dxGeomUserData* data = dGeomGetUserData(shape);
    const dBodyID body = dGeomGetBody(shape);
    if (!data->callback || !body)
        return;

    dVector3 velocity;
    dBodyGetPointVel(body, c.pos[0], c.pos[1], c.pos[2], velocity);
    dMass mass;
    dBodyGetMass(body, &mass);

    SPHLevelContact contact;
    contact.triangle = triangle;
    contact.body = contact_side(data, data->material);
    contact.point.set(cast_fv(c.pos));
    // The level is the first shape of these contacts.
    contact.normal.invert(cast_fv(c.normal));
    contact.depth = c.depth;
    contact.impact = _abs(dDOT(velocity, c.normal)) * _sqrt(mass.mass);
    inl_ph_world().contact_events().add(data->callback, contact);
}

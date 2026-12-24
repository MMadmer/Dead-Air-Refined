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
    side.callback_data = data->callback_data;
    side.bone = data->bone_id;
    return side;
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

    float Energy() const override
    {
        return E_NL(dGeomGetBody(m_contact.geom.g1), dGeomGetBody(m_contact.geom.g2), m_contact.geom.normal);
    }

    float OtherEnergy() const override
    {
        const dBodyID body = dGeomGetBody(OtherGeom());
        return body ? E_NlS(body, m_contact.geom.normal, m_first ? -1.f : 1.f) : 0.f;
    }

    Fvector OwnPosition() const override { return cast_fv(dGeomGetPosition(OwnGeom())); }

    bool OwnLastPosition(Fvector& position) const override
    {
        const dxGeomUserData* data = retrieveGeomUserData(OwnGeom());
        if (!data || data->last_pos[0] == -dInfinity)
            return false;
        position.set(cast_fv(data->last_pos));
        return true;
    }

    bool PassedPlane(Fvector& plane_normal, float& distance) const override
    {
        const dxGeomUserData* data = retrieveGeomUserData(OwnGeom());
        if (other.shape || !data || !data->pushing_neg)
            return false;
        Triangle triangle;
        CalculateTriangle(data->neg_tri, OwnGeom(), triangle, inl_ph_world().ObjectSpace().GetStaticVerts());
        plane_normal.set(cast_fv(triangle.norm));
        distance = triangle.dist;
        return true;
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
            PushOwn();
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

    void PushOwn()
    {
        const dBodyID body = dGeomGetBody(OwnGeom());
        VERIFY(body);
        const dJointID joint = response == respOwnLimited ?
            dJointCreateContactSpecial(nullptr, ContactGroup, &m_contact) :
            dJointCreateContact(nullptr, ContactGroup, &m_contact);
        // A body belongs to the island of its object, joined with others for the step.
        static_cast<CPHIsland*>(body->world)->DActiveIsland()->ConnectJoint(joint);
        dJointAttach(joint, m_first ? body : nullptr, m_first ? nullptr : body);
    }
};
} // namespace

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
    data->callback(contact);
}

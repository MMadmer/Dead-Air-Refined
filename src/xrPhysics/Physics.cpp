#include "StdAfx.h"

#include <limits>

#include "PHDynamicData.h"
#include "Physics.h"
#include "tri-colliderknoopc/dTriList.h"
#include "PHContactBodyEffector.h"

#ifdef DEBUG
#include "debug_output.h"
#endif
///////////////////////////////////////////////////////////////
#include "ode/ode/src/collision_kernel.h"
#include "ode/ode/src/joint.h"
#include "ode/ode/src/objects.h"

extern CPHWorld* ph_world;
///////////////////////////////////////////////////////////////////

#include "ExtendedGeom.h"
#include "PHWorld.h"

const float default_w_limit = 9.8174770f; //(M_PI/16.f/(fixed_step=0.02f));
const float default_l_limit = 150.f; //(3.f/fixed_step=0.02f);
const float default_l_scale = 1.01f;
const float default_w_scale = 1.01f;
const float default_k_l = 0.0002f; // square resistance !!
const float default_k_w = 0.05f;

// base	params
const float base_fixed_step = 0.02f;
const float base_erp = 0.54545456f;
const float base_cfm = 1.1363636e-006f;
// base params
float fixed_step = 0.01f;
float world_cfm = CFM(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
float world_erp = ERP(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
float world_spring = 1.0f * SPRING(world_cfm, world_erp);
float world_damping = 1.0f * DAMPING(world_cfm, world_erp);

const float default_world_gravity = 2 * 9.81f;

/////////////////////////////////////////////////////

int phIterations = 18;
float phTimefactor = 1.f;
Fbox phBoundaries = {1000.f, 1000.f, -1000.f, -1000.f};
dWorldID phWorld;

/////////////////////////////////////
dJointGroupID ContactGroup;
CPHContactBodyEffectors ContactEffectors;

void EndContactsPass()
{
    dJointGroupEmpty(ContactGroup);
    ContactEffectors.EndPass();
    inl_ph_world().tell_contacts();
}

IC static int CollideIntoGroup(
    dGeomID o1, dGeomID o2, dJointGroupID jointGroup, CPHIsland* world, const int& MAX_CONTACTS)
{
    const int RS = 800 + 10;
    const int N = RS;

    static dContact contacts[RS];
    int collided_contacts = 0;
    // get the contacts up to a maximum of N contacts
    int n;

    if (!o1 || !o2)
        return 0;
    n = dCollide(o1, o2, N, &contacts[0].geom, sizeof(dContact));

    if (n > N - 1)
        n = N - 1;
    int i;

    for (i = 0; i < n; ++i)
    {
        dContact& c = contacts[i];
        dContactGeom& cgeom = c.geom;
        dSurfaceParameters& surface = c.surface;
        dGeomID g1 = cgeom.g1;
        dGeomID g2 = cgeom.g2;
        // dCollide names the geoms itself, and for a composite body those are nested ones that can
        // be gone by the time the contact is processed (a grenade destroyed mid-step). A contact
        // without both geoms has nothing to resolve.
        if (!g1 || !g2)
            continue;
        bool pushing_neg = false;
        bool do_collide = true;
        dxGeomUserData* usr_data_1 = nullptr;
        dxGeomUserData* usr_data_2 = nullptr;
        u16 material_idx_1 = 0;
        u16 material_idx_2 = 0;

        surface.mu = 1.f; // 5000.f;
        surface.soft_erp = 1.f; // ERP(world_spring,world_damping);
        surface.soft_cfm = 1.f; // CFM(world_spring,world_damping);
        surface.bounce = 0.01f; // 0.1f;
        surface.bounce_vel = 1.5f; // 0.005f;
        usr_data_1 = retrieveGeomUserData(g1);
        usr_data_2 = retrieveGeomUserData(g2);
        ///////////////////////////////////////////////////////////////////////////////////////////////////
        if (usr_data_2)
            material_idx_2 = usr_data_2->material;
        if (usr_data_1)
            material_idx_1 = usr_data_1->material;
        bool is_tri_1 = dTriListClass == dGeomGetClass(g1);
        bool is_tri_2 = dTriListClass == dGeomGetClass(g2);
        if (!is_tri_2 && !is_tri_1)
            surface.mode = 0;
        if (is_tri_1)
            material_idx_1 = (u16)surface.mode;
        if (is_tri_2)
            material_idx_2 = (u16)surface.mode;
        SGameMtl* material_1 = GMLib.GetMaterialByIdx(material_idx_1);
        SGameMtl* material_2 = GMLib.GetMaterialByIdx(material_idx_2);

        // the triangle material index comes from level data; previously a bad one fed
        // OOB garbage into spring/friction - the contact is skipped and named instead
        if (!material_1 || !material_2)
        {
            static u32 hits = 0;
            ++hits;
            if (hits <= 5 || (hits % 500) == 0)
                Msg("! Collision: material not found (%u / %u) - contact skipped (case %u)",
                    (u32)material_idx_1, (u32)material_idx_2, hits);
            continue;
        }
        ////////////////params can be changed in
        /// callbacks//////////////////////////////////////////////////////////////////////////
        surface.mode = dContactApprox1 | dContactSoftERP | dContactSoftCFM;
        float spring = material_2->fPHSpring * material_1->fPHSpring * world_spring;
        float damping = material_2->fPHDamping * material_1->fPHDamping * world_damping;
        surface.soft_erp = ERP(spring, damping);
        surface.soft_cfm = CFM(spring, damping);
        surface.mu = material_2->fPHFriction * material_1->fPHFriction;
        /////////////////////////////////////////////////////////////////////////////////////////////////

        Flags32& flags_1 = material_1->Flags;
        Flags32& flags_2 = material_2->Flags;

        if (is_tri_1)
        {
#pragma warning(push)
#pragma warning(disable : 4245)
            if (material_1->Flags.test(SGameMtl::flSlowDown) && !(usr_data_2->pushing_neg || usr_data_2->pushing_b_neg))
#pragma warning(pop)
            {
                dBodyID body = dGeomGetBody(g2);
                R_ASSERT2(body, "static - static collision !!!");
                ContactEffectors.Add(body, c, material_1);
            }
            if (material_1->Flags.test(SGameMtl::flPassable))
                do_collide = false;
        }
        if (is_tri_2)
        {
#pragma warning(push)
#pragma warning(disable : 4245)
            if (material_2->Flags.test(SGameMtl::flSlowDown) && !(usr_data_1->pushing_neg || usr_data_1->pushing_b_neg))
#pragma warning(pop)
            {
                dBodyID body = dGeomGetBody(g1);
                R_ASSERT2(body, "static - static collision !!!");
                ContactEffectors.Add(body, c, material_2);
            }
            if (material_2->Flags.test(SGameMtl::flPassable))
                do_collide = false;
        }

        if (flags_1.test(SGameMtl::flBounceable) && flags_2.test(SGameMtl::flBounceable))
        {
            surface.mode |= dContactBounce;
            surface.bounce_vel = std::max(material_1->fPHBounceStartVelocity, material_2->fPHBounceStartVelocity);
            surface.bounce = std::min(material_1->fPHBouncing, material_2->fPHBouncing);
        }
        /////////////////////////////////////////////////////////////////////////////////////////////////
        call_contact_callbacks(c, false, material_idx_1, material_idx_2, do_collide);
        call_contact_callbacks(c, true, material_idx_1, material_idx_2, do_collide);

        if (usr_data_2)
        {
            usr_data_2->pushing_b_neg = usr_data_2->pushing_b_neg &&
                !GMLib.GetMaterialByIdx(usr_data_2->b_neg_tri->material)->Flags.test(SGameMtl::flPassable);
            usr_data_2->pushing_neg = usr_data_2->pushing_neg &&
                !GMLib.GetMaterialByIdx(usr_data_2->neg_tri->material)->Flags.test(SGameMtl::flPassable);
            pushing_neg = usr_data_2->pushing_b_neg || usr_data_2->pushing_neg;
            if (usr_data_2->ph_object)
            {
                usr_data_2->ph_object->InitContact(&c, do_collide, material_idx_1, material_idx_2);
            }
        }
        ///////////////////////////////////////////////////////////////////////////////////////
        if (usr_data_1)
        {
            usr_data_1->pushing_b_neg = usr_data_1->pushing_b_neg &&
                !GMLib.GetMaterialByIdx(usr_data_1->b_neg_tri->material)->Flags.test(SGameMtl::flPassable);
            usr_data_1->pushing_neg = usr_data_1->pushing_neg &&
                !GMLib.GetMaterialByIdx(usr_data_1->neg_tri->material)->Flags.test(SGameMtl::flPassable);
            pushing_neg = usr_data_1->pushing_b_neg || usr_data_1->pushing_neg;
            if (usr_data_1->ph_object)
            {
                usr_data_1->ph_object->InitContact(&c, do_collide, material_idx_1, material_idx_2);
            }
        }

        if (pushing_neg)
            surface.mu = std::numeric_limits<dReal>::max();

        if (do_collide && collided_contacts < MAX_CONTACTS)
        {
            ++collided_contacts;
#ifdef DEBUG
            if (debug_output().ph_dbg_draw_mask().test(phDbgDrawContacts))
                debug_output().DBG_DrawContact(
                    cast_fv(c.geom.pos), cast_fv(c.geom.normal), c.geom.depth, IsCyliderContact(c));
#endif
            dJointID contact_joint = dJointCreateContact(nullptr, jointGroup, &c);
            world->ConnectJoint(contact_joint);
            dJointAttach(contact_joint, dGeomGetBody(g1), dGeomGetBody(g2));
        }
    }
    return collided_contacts;
}

void NearCallback(CPHObject* obj1, CPHObject* obj2, dGeomID o1, dGeomID o2)
{
    CPHIsland* island1 = obj1->DActiveIsland();
    CPHIsland* island2 = obj2->DActiveIsland();
    obj2->near_callback(obj1);
    int MAX_CONTACTS = -1;
    if (!island1->CanMerge(island2, MAX_CONTACTS))
        return;
    if (CollideIntoGroup(o1, o2, ContactGroup, island1, MAX_CONTACTS) != 0)
    {
        obj1->MergeIsland(obj2);
        if (!obj2->is_active())
            obj2->EnableObject(obj1);
    }
}

void CollideStatic(dGeomID o2, CPHObject* obj2)
{
    CPHIsland* island2 = obj2->DActiveIsland();
    CollideIntoGroup(ph_world->GetMeshGeom(), o2, ContactGroup, island2, island2->MaxJoints());
}

void BodyCutForce(dBodyID body, float l_limit, float w_limit)
{
    const dReal wa_limit = w_limit / fixed_step;
    const dReal* force = dBodyGetForce(body);
    dReal force_mag = dSqrt(dDOT(force, force));

    // body mass
    dMass m;
    dBodyGetMass(body, &m);

    dReal force_limit = l_limit / fixed_step * m.mass;

    if (force_mag > force_limit)
    {
        dBodySetForce(body, force[0] / force_mag * force_limit, force[1] / force_mag * force_limit,
            force[2] / force_mag * force_limit);
    }

    const dReal* torque = dBodyGetTorque(body);
    dReal torque_mag = dSqrt(dDOT(torque, torque));

    if (torque_mag < 0.001f)
        return;

    dMatrix3 tmp, invI, I;

    // compute inertia tensor in global frame
    dMULTIPLY2_333(tmp, m.I, body->posr.R);
    dMULTIPLY0_333(I, body->posr.R, tmp);

    // compute inverse inertia tensor in global frame
    dMULTIPLY2_333(tmp, body->invI, body->posr.R);
    dMULTIPLY0_333(invI, body->posr.R, tmp);

    // angular accel
    dVector3 wa;
    dMULTIPLY0_331(wa, invI, torque);
    dReal wa_mag = dSqrt(dDOT(wa, wa));

    if (wa_mag > wa_limit)
    {
        // scale w
        for (int i = 0; i < 3; ++i)
            wa[i] *= wa_limit / wa_mag;
        dVector3 new_torqu;

        dMULTIPLY0_331(new_torqu, I, wa);

        dBodySetTorque(body, new_torqu[0], new_torqu[1], new_torqu[2]);
    }
}

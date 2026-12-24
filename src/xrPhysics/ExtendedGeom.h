#pragma once

#include "PHObject.h"

#include <ode/common.h>
#include <ode/collision.h>
#include "ContactEvents.h"
#include "PhysicsCommon.h"
#include "MathUtils.h"
#ifdef DEBUG
#include "debug_output.h"
#endif

class IPhysicsShellHolder;

class CObjectContactCallback
{
    CObjectContactCallback* next;
    ObjectContactCallbackFun* callback;

public:
    CObjectContactCallback(ObjectContactCallbackFun* c) : callback(c)
    {
        next = nullptr;
        VERIFY(c);
    }
    ~CObjectContactCallback() { xr_delete(next); }
    void Add(ObjectContactCallbackFun* c)
    {
        VERIFY(c);
        VERIFY(callback != c);

        if (next)
        {
            next->Add(c);
        }
        else
        {
            next = xr_new<CObjectContactCallback>(c);
        }
    }
    bool HasCallback(ObjectContactCallbackFun* c)
    {
        for (CObjectContactCallback* i = this; i; i = i->next)
        {
            VERIFY(i->callback);
            if (c == i->callback)
                return true;
        }
        return false;
    }

    static void RemoveCallback(CObjectContactCallback*& callbacks, ObjectContactCallbackFun* c)
    {
        if (!callbacks)
            return;
        VERIFY(c);
        VERIFY(callbacks->callback);

        if (c == callbacks->callback)
        {
            CObjectContactCallback* del = callbacks;
            callbacks = callbacks->next;
            del->next = nullptr;
            xr_delete(del);
            VERIFY(!callbacks || !callbacks->HasCallback(c));
        }
        else
        {
            for (CObjectContactCallback *i = callbacks->next, *p = callbacks; i;)
            {
                VERIFY(p->callback);
                VERIFY(i->callback);
                VERIFY(i);
                VERIFY(p);
                if (c == i->callback)
                {
                    CObjectContactCallback* del = i;
                    p->next = i->next;
                    del->next = nullptr;
                    xr_delete(del);
                    VERIFY(!callbacks->HasCallback(c));
                    break;
                }
                i = i->next;
                p = p->next;
                VERIFY(p->next == i);
            }
        }
    }

    void Call(bool& do_collide, SPHContact& contact)
    {
        // A callback may remove itself from the list.
        for (CObjectContactCallback *i = this, *following; i; i = following)
        {
            following = i->next;
            VERIFY(i->callback);
            i->callback(do_collide, contact);
        }
    }
};

class CGameObject;

struct dxGeomUserData
{
    dVector3 last_pos;
    bool pushing_neg, pushing_b_neg, b_static_colide;
    CDB::TRI *neg_tri, *b_neg_tri;
    CPHObject* ph_object;
    IPhysicsShellHolder* ph_ref_object;
    u16 material;
    u16 tri_material;
    ContactCallbackFun* callback;
    CObjectContactCallback* object_callbacks;
    const SPHContactOwner* contacts{}; // of the body or the static shell the shape is in
    u16 element_position;
    u16 bone_id;
    xr_vector<int> cashed_tries;
    Fvector last_aabb_size;
    Fvector last_aabb_pos;
    u32 terrain_serial{}; // CDB::MODEL::terrain_serial of what is kept above

};

IC dxGeomUserData* dGeomGetUserData(dxGeom* geom) { return (dxGeomUserData*)dGeomGetData(geom); }

IC dGeomID retrieveGeom(dGeomID geom)
{
    if (dGeomGetClass(geom) == dGeomTransformClass)
        return dGeomTransformGetGeom(geom);
    else
        return geom;
}
IC dxGeomUserData* retrieveGeomUserData(dGeomID geom)
{
    return dGeomGetUserData(retrieveGeom(geom));
}

// Does with a contact what the rules of its two shapes say, and keeps it for those who listen.
void apply_contact_rules(dContact& c, u16 material_idx_1, u16 material_idx_2, bool& do_collide);

// Lets the callbacks of one shape of a contact judge it: what they decide goes into the contact and do_collide.
void call_contact_callbacks(dContact& c, bool first, u16 material_idx_1, u16 material_idx_2, bool& do_collide);
// Tells the callback of a shape about its contact with a triangle of the level.
void call_level_contact_callback(dGeomID shape, CDB::TRI* triangle, const dContactGeom& c);

IC IPhysicsShellHolder* retrieveRefObject(dGeomID geom)
{
    dxGeomUserData* ud = dGeomGetUserData(retrieveGeom(geom));
    if (ud)
        return ud->ph_ref_object;
    else
        return nullptr;
}
IC void dGeomCreateUserData(dxGeom* geom)
{
    if (!geom)
        return;
    dGeomSetData(geom, xr_new<dxGeomUserData>());
    (dGeomGetUserData(geom))->pushing_neg = false;
    (dGeomGetUserData(geom))->pushing_b_neg = false;
    (dGeomGetUserData(geom))->b_static_colide = true;

    (dGeomGetUserData(geom))->last_pos[0] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[1] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[2] = -dInfinity;

    (dGeomGetUserData(geom))->ph_object = nullptr;
    (dGeomGetUserData(geom))->material = 0;
    (dGeomGetUserData(geom))->tri_material = 0;
    (dGeomGetUserData(geom))->callback = nullptr;
    (dGeomGetUserData(geom))->object_callbacks = nullptr;
    (dGeomGetUserData(geom))->ph_ref_object = nullptr;
    (dGeomGetUserData(geom))->element_position = u16(-1);
    (dGeomGetUserData(geom))->bone_id = u16(-1);

    (dGeomGetUserData(geom))->last_aabb_size.set(0, 0, 0);
}

IC void dGeomDestroyUserData(dxGeom* geom)
{
    if (!geom)
        return;
    dxGeomUserData* P = dGeomGetUserData(geom);
    if (P)
    {
#ifdef DEBUG
        debug_output().dbg_total_saved_tries() -= P->cashed_tries.size();
#endif
        P->cashed_tries.clear();
        xr_delete(P->object_callbacks);
    }
    xr_delete(P);
    dGeomSetData(geom, nullptr);
}

IC void dGeomUserDataSetPhObject(dxGeom* geom, CPHObject* phObject) { (dGeomGetUserData(geom))->ph_object = phObject; }
IC void dGeomUserDataSetPhysicsRefObject(dxGeom* geom, IPhysicsShellHolder* phRefObject)
{
    (dGeomGetUserData(geom))->ph_ref_object = phRefObject;
}

IC void dGeomUserDataSetContactCallback(dxGeom* geom, ContactCallbackFun* callback)
{
    (dGeomGetUserData(geom))->callback = callback;
}

IC void dGeomUserDataSetObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    xr_delete((dGeomGetUserData(geom))->object_callbacks);
    if (obj_callback)
        (dGeomGetUserData(geom))->object_callbacks = xr_new<CObjectContactCallback>(obj_callback);
}

IC void dGeomUserDataAddObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    if ((dGeomGetUserData(geom))->object_callbacks)
    {
        (dGeomGetUserData(geom))->object_callbacks->Add(obj_callback);
    }
    else
        dGeomUserDataSetObjectContactCallback(geom, obj_callback);
}

IC void dGeomUserDataRemoveObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    CObjectContactCallback::RemoveCallback((dGeomGetUserData(geom))->object_callbacks, (obj_callback));
}

IC void dGeomUserDataSetElementPosition(dxGeom* geom, u16 e_pos) { (dGeomGetUserData(geom))->element_position = e_pos; }
IC void dGeomUserDataSetBoneId(dxGeom* geom, u16 bone_id) { (dGeomGetUserData(geom))->bone_id = bone_id; }
IC void dGeomUserDataResetLastPos(dxGeom* geom)
{
    (dGeomGetUserData(geom))->last_pos[0] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[1] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[2] = -dInfinity;
    (dGeomGetUserData(geom))->pushing_neg = false;
    (dGeomGetUserData(geom))->pushing_b_neg = false;
    (dGeomGetUserData(geom))->b_static_colide = true;

    (dGeomGetUserData(geom))->last_aabb_size.set(0, 0, 0);
}
IC void dGeomUserDataClearCashedTries(dxGeom* geom)
{
    dxGeomUserData* P = dGeomGetUserData(geom);

#ifdef DEBUG
    debug_output().dbg_total_saved_tries() -= P->cashed_tries.size();
#endif
    P->cashed_tries.clear();
    P->last_aabb_size.set(0.f, 0.f, 0.f);
}
#ifdef DEBUG
bool IsCyliderContact(const dContact& c);
#endif

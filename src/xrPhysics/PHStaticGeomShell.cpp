#include "StdAfx.h"

#include "IPHStaticGeomShell.h"

#include "ContactEvents.h"
#include "ExtendedGeom.h"
#include "IClimableObject.h"
#include "IPhysicsShellHolder.h"
#include "PHCharacterBase.h"
#include "PHDynamicData.h"
#include "PHObject.h"
#include "PHUpdateObject.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"
#include "SpaceUtils.h"

#include "Include/xrRender/Kinematics.h"

extern CPHWorld* ph_world;

namespace
{
// A thing that stands until it breaks.
class CStandingBox final : public IPHStaticGeomShell
{
    SPHContactOwner m_contacts;
    Solver::BodyId m_body;
    IKinematics& m_model;

public:
    CStandingBox(IPhysicsShellHolder& holder, IKinematics& model, const Fobb& box, ContactEventFun* listener)
        : m_model(model)
    {
        m_contacts.rules.owner = &holder;
        m_contacts.rules.heard = true;
        m_contacts.listeners.push_back(listener);
        m_contacts.holder = &holder;

        const Solver::Part part{box, GMLib.GetMaterialIdx("objects\\small_box")};
        Solver::BodyDesc desc;
        desc.parts = {&part, 1};
        desc.place = holder.ObjectXFORM();
        desc.motion = Solver::Motion::still;
        desc.classes = 0;
        desc.rules = m_contacts.rules;
        desc.owner = &m_contacts;
        m_body = ph_world->Bodies().add(desc);
        m_model.HoldPose(true);
    }

    ~CStandingBox() override
    {
        m_model.HoldPose(false);
        if (m_body != Solver::BodyId::none)
            ph_world->Bodies().remove(m_body);
    }
};

// A ladder: a box in the world of the characters, who climb what they come near to.
class CLadderBox final : public CPHObject, public CPHUpdateObject, public IPHStaticGeomShell
{
    IClimableObject& m_climable;
    dGeomID m_box;

    dGeomID dSpacedGeom() override { return m_box; }
    void get_spatial_params() override { spatialParsFromDGeom(m_box, spatial.sphere.P, AABB, spatial.sphere.R); }
    // Only what moves is updated by the world; a ladder is for as long as somebody is at it.
    void EnableObject(CPHObject* /*obj*/) override { CPHUpdateObject::Activate(); }
    void InitContact(dContact*, bool&, u16, u16) override {}
    u16 get_elements_number() override { return 0; }
    CPHSynchronize* get_element_sync(u16) override { return nullptr; }
    void PhTune(float /*step*/) override {}
    void PhDataUpdate(float step) override
    {
        Island().Step(step);
        Island().Unmerge();
        CPHUpdateObject::Deactivate();
    }
    void near_callback(CPHObject* obj) override
    {
        if (obj && obj->CastType() == tpCharacter)
            static_cast<CPHCharacterBase*>(obj)->SetElevator(&m_climable);
    }
#ifdef DEBUG
    IPhysicsShellHolder* ref_object() override { return retrieveRefObject(m_box); }
#endif

public:
    CLadderBox(IClimableObject& climable, IPhysicsShellHolder& holder, const Fobb& box,
        ObjectContactCallbackFun* callback)
        : m_climable(climable),
          m_box(dCreateBox(nullptr, box.m_halfsize.x * 2.f, box.m_halfsize.y * 2.f, box.m_halfsize.z * 2.f))
    {
        dGeomCreateUserData(m_box);
        dGeomUserDataSetPhObject(m_box, this);
        dGeomUserDataSetPhysicsRefObject(m_box, &holder);
        dGeomUserDataSetObjectContactCallback(m_box, callback);
        dGeomGetUserData(m_box)->material = climable.Material();

        Fmatrix place;
        box.xform_get(place);
        place.mulA_43(holder.ObjectXFORM());
        dMatrix3 turn;
        PHDynamicData::FMXtoDMX(place, turn);
        dGeomSetPosition(m_box, place.c.x, place.c.y, place.c.z);
        dGeomSetRotation(m_box, turn);

        collide_classes().bits &= ~cbClassDynamic;
        spatial_register();
    }

    ~CLadderBox() override
    {
        spatial_unregister();
        dGeomDestroyUserData(m_box);
        dGeomDestroy(m_box);
    }
};
} // namespace

IPHStaticGeomShell* P_BuildStaticGeomShell(IPhysicsShellHolder* obj, ContactEventFun* listener)
{
    IKinematics* K = obj->ObjectKinematics();
    R_ASSERT2(K, "need visual to build");
    K->CalculateBones(TRUE);

    Fobb box;
    box.xform_set(Fidentity);
    K->GetBox().getradius(box.m_halfsize);
    return xr_new<CStandingBox>(*obj, *K, box, listener);
}

IPHStaticGeomShell* P_BuildLeaderGeomShell(
    IClimableObject& ladder, IPhysicsShellHolder& holder, ObjectContactCallbackFun* callback, const Fobb& b)
{
    return xr_new<CLadderBox>(ladder, holder, b, callback);
}

void DestroyStaticGeomShell(IPHStaticGeomShell*& p) { xr_delete(p); }

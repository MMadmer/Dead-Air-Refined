#pragma once

#include "PHGeometryOwner.h"
#include "PHObject.h"
#include "PHUpdateObject.h"
#include "IPHStaticGeomShell.h"
class IKinematics;
class CPHStaticGeomShell : public CPHGeometryOwner, public CPHObject, public CPHUpdateObject, public IPHStaticGeomShell
{
#ifdef DEBUG
    IPhysicsShellHolder* ref_object() override { return CPHGeometryOwner::PhysicsRefObject(); }
#endif

    IKinematics* m_held_model{};

    void get_spatial_params() override;
    void EnableObject(CPHObject* obj) override { CPHUpdateObject::Activate(); }
    dGeomID dSpacedGeom() override { return dSpacedGeometry(); }
    void PhDataUpdate(dReal step) override;
    void PhTune(dReal step) override {}
    void InitContact(dContact* c, bool& do_collide, u16 /*material_idx_1*/, u16 /*material_idx_2*/) override {}
    u16 get_elements_number() override { return 0; };
    CPHSynchronize* get_element_sync(u16 element) override { return nullptr; };
public:
    void Activate(const Fmatrix& form);
    void Deactivate();
    // The model stands still for as long as the shell does; nullptr lets it go.
    void hold_pose_of(IKinematics* model);
    CPHStaticGeomShell();
    ~CPHStaticGeomShell() override{};
};

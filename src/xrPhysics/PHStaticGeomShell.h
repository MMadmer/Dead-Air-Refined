#pragma once

#include "PHGeometryOwner.h"
#include "PHObject.h"
#include "PHUpdateObject.h"
#include "IPHStaticGeomShell.h"
class CPHStaticGeomShell : public CPHGeometryOwner, public CPHObject, public CPHUpdateObject, public IPHStaticGeomShell
{
#ifdef DEBUG
    IPhysicsShellHolder* ref_object() override { return CPHGeometryOwner::PhysicsRefObject(); }
#endif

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
    CPHStaticGeomShell();
    ~CPHStaticGeomShell() override{};
};

// CPHStaticGeomShell* P_BuildStaticGeomShell(CGameObject* obj,ObjectContactCallbackFun* object_contact_callback);
// CPHStaticGeomShell* P_BuildStaticGeomShell(CGameObject* obj,ObjectContactCallbackFun* object_contact_callback,Fobb
// &b);
// void				P_BuildStaticGeomShell(CPHStaticGeomShell* shell,CGameObject* obj,ObjectContactCallbackFun*
// object_contact_callback,Fobb &b);

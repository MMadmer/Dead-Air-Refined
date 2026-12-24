#pragma once

#include "CollideClasses.h"
#include "xrCDB/ISpatial.h"
#include "PHItemList.h"
#include "PHIsland.h"
class SpatialBase;
using qResultVec = xr_vector<ISpatial*>;
class CPHObject;
class CPHUpdateObject;
class CPHSynchronize;

using CollideCallback = void (CPHObject* obj1, CPHObject* obj2, dGeomID o1, dGeomID o2);
#ifdef DEBUG
class IPhysicsShellHolder;
#endif
class CPHObject : public SpatialBase
{
    DECLARE_PHLIST_ITEM(CPHObject)

    Flags8 m_flags;

    enum
    {
        st_activated = (1 << 0),
        st_freezed = (1 << 1),
        st_dirty = (1 << 2)
    };

    CPHIsland m_island;
    SPHCollideClasses m_classes;

public:
    enum ECastType
    {
        tpNotDefinite,
        tpCharacter
    };

protected:
    Fvector AABB;

protected:
    virtual dGeomID dSpacedGeom() = 0;
    virtual void get_spatial_params() = 0;
    void spatial_register() override;
    CPHObject* SelfPointer() { return this; }
public:
    CPHObject* dcast_PHObject() final { return this; }
    void IslandReinit() { m_island.Unmerge(); }
    void IslandStep(dReal step) { m_island.Step(step); }
    void MergeIsland(CPHObject* obj) { m_island.Merge(&obj->m_island); }
    CPHIsland& Island() { return m_island; }
    dWorldID DActiveWorld() { return m_island.DActiveWorld(); }
    CPHIsland* DActiveIsland() { return m_island.DActiveIsland(); }
    dWorldID DWorld() { return m_island.DWorld(); }
    virtual void FreezeContent();
    virtual void UnFreezeContent();
    virtual void EnableObject(CPHObject* obj);
    virtual bool DoCollideObj();
    virtual bool step_single(dReal step);
    void reinit_single();
    void step(float time);
    virtual void PhDataUpdate(dReal step) = 0;
    virtual void PhTune(dReal step) = 0;
    void spatial_move() override;
    virtual void InitContact(dContact* c, bool& do_collide, u16 /*material_idx_1*/, u16 /*material_idx_2*/) = 0;
    virtual void CutVelocity(float l_limit, float a_limit){};

    void Freeze();
    void UnFreeze();
    IC bool IsFreezed() { return !!(m_flags.test(st_freezed)); }
    virtual u16 get_elements_number() = 0;
    virtual CPHSynchronize* get_element_sync(u16 element) = 0;

    CPHObject();
    void activate();
    IC bool is_active() const { return !!m_flags.test(st_activated) /*b_activated*/; }
    void deactivate();
    void collision_disable();
    void collision_enable();
    virtual void Collide();
    virtual void near_callback(CPHObject* obj) { ; }
    virtual ECastType CastType() { return tpNotDefinite; }
#ifdef DEBUG
    virtual IPhysicsShellHolder* ref_object() = 0;
    void dbg_draw_aabb() const;
#endif

    SPHCollideClasses& collide_classes() { return m_classes; }
    const SPHCollideClasses& collide_classes() const { return m_classes; }
    void CollideDynamics();
};

DEFINE_PHITEM_LIST(CPHObject, PH_OBJECT_STORAGE, PH_OBJECT_I)

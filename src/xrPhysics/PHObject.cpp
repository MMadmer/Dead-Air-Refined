#include "StdAfx.h"

#include "Physics.h"
#include "PHObject.h"
#include "PHWorld.h"
#ifdef DEBUG
#include "debug_output.h"
#endif

extern CPHWorld* ph_world;

CPHObject::CPHObject() : SpatialBase(physics_bodies())
{
    m_flags.flags = 0;
    spatial.type |= STYPE_PHYSIC;
    m_island.Init();
}

void CPHObject::activate()
{
    R_ASSERT2(dSpacedGeom(), "trying to activate destroyed or not created object!");
    if (m_flags.test(st_activated))
        return;
    if (m_flags.test(st_freezed))
    {
        UnFreeze();
        return;
    }
    ph_world->AddObject(this);
    m_flags.set(st_activated, TRUE);
}

void CPHObject::EnableObject(CPHObject* obj) { activate(); }
void CPHObject::deactivate()
{
    if (!m_flags.test(st_activated))
        return;
    VERIFY2(m_island.IsActive(), "can not do it during processing");
    ph_world->RemoveObject(PH_OBJECT_I(this));
    m_flags.set(st_activated, FALSE);
}

void CPHObject::spatial_move()
{
    get_spatial_params();
    SpatialBase::spatial_move();
    m_flags.set(st_dirty, TRUE);
}

void CPHObject::Collide()
{
    CollideDynamics();
    if (classes_collide_level(m_classes.bits))
        CollideStatic(dSpacedGeom(), this);
    m_flags.set(st_dirty, FALSE);
}
void CPHObject::CollideDynamics()
{
    physics_bodies().q_box(ph_world->r_spatial, STYPE_PHYSIC, spatial.sphere.P, AABB);
    qResultVec& result = ph_world->r_spatial;
    auto i = result.begin(), e = result.end();
    for (; i != e; ++i)
    {
        CPHObject* obj2 = smart_cast<CPHObject*>(*i);
        VERIFY(obj2);
        if (obj2 == this || !obj2->m_flags.test(st_dirty))
            continue;
        if (classes_collide(m_classes, obj2->m_classes))
            NearCallback(this, obj2, dSpacedGeom(), obj2->dSpacedGeom());
    }
}
void CPHObject::reinit_single()
{
    IslandReinit();
    qResultVec& result = ph_world->r_spatial;
    auto i = result.begin(), e = result.end();
    for (; i != e; ++i)
    {
        CPHObject* obj = smart_cast<CPHObject*>(*i);
        VERIFY(obj);
        obj->IslandReinit();
    }
    result.clear();
    EndContactsPass();
}

bool CPHObject::step_single(dReal step)
{
    CollideDynamics();
    bool ret = !m_island.IsObjGroun();
    if (ret)
    {
        // PhTune							(step);
        IslandStep(step);
        reinit_single();
        // PhDataUpdate					(step);
        spatial_move();
        CollideDynamics();
        ret = !m_island.IsObjGroun();
    }
    reinit_single();
    return ret;
}

void CPHObject::step(float time) // it is still not a true step for object because it collide the object only not
                                 // subsequent collision is doing
{
    ph_world->r_spatial.clear();
    reinit_single();
    Collide();
    IslandStep(time);
    reinit_single();
}

bool CPHObject::DoCollideObj()
{
    CollideDynamics();
    bool ret = m_island.IsObjGroun();
    reinit_single();
    return ret;
}

void CPHObject::FreezeContent()
{
    R_ASSERT(!m_flags.test(st_freezed));
    m_flags.set(st_freezed, TRUE);
    m_flags.set(st_activated, FALSE);
}
void CPHObject::UnFreezeContent()
{
    R_ASSERT(m_flags.test(st_freezed));
    m_flags.set(st_freezed, FALSE);
    m_flags.set(st_activated, TRUE);
}

void CPHObject::spatial_register()
{
    get_spatial_params();
    collision_enable();
    m_flags.set(st_dirty, TRUE);
}

void CPHObject::collision_disable() { SpatialBase::spatial_unregister(); }
void CPHObject::collision_enable() { SpatialBase::spatial_register(); }
void CPHObject::Freeze()
{
    if (!m_flags.test(st_activated))
        return;
    ph_world->RemoveObject(this);
    ph_world->AddFreezedObject(this);
    FreezeContent();
}

void CPHObject::UnFreeze()
{
    if (!m_flags.test(st_freezed))
        return;
    UnFreezeContent();
    ph_world->RemoveFreezedObject(this);
    ph_world->AddObject(this);
}

CPHUpdateObject::CPHUpdateObject() { b_activated = false; }
void CPHUpdateObject::Activate()
{
    if (b_activated)
        return;
    ph_world->AddUpdateObject(this);
    b_activated = true;
}

void CPHUpdateObject::Deactivate()
{
    if (!b_activated)
        return;
    ph_world->RemoveUpdateObject(this);
    b_activated = false;
}

#ifdef DEBUG
void CPHObject::dbg_draw_aabb() const
{
    debug_output().DBG_DrawAABB(spatial.sphere.P, AABB, color_xrgb(255, 0, 0));
}
#endif

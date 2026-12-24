////////////////////////////////////////////////////////////////////////////
//	Module 		: vision_client.cpp
//	Created 	: 11.06.2007
//  Modified 	: 11.06.2007
//	Author		: Dmitriy Iassenev
//	Description : vision client
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "vision_client.h"
#include "Entity.h"
#include "visual_memory_manager.h"
#include "frame_systems.h"

IC const CEntity& vision_client::object() const
{
    VERIFY(m_object);
    return (*m_object);
}

vision_client::vision_client(CEntity* object, const u32& update_interval) : m_object(object), m_eye(object, *this)
{
    VERIFY(m_object);

    m_visual = xr_new<CVisualMemoryManager>(this);

    shedule.t_min = update_interval;
    shedule.t_max = shedule.t_min;
    shedule_register();
}

vision_client::~vision_client()
{
    shedule_unregister();
    xr_delete(m_visual);
}

bool vision_client::eye_open() const { return object().g_Alive(); }

Fvector vision_client::eye_place()
{
    View& v = m_view;
    camera(v.position, v.direction, v.normal, v.field_of_view, v.aspect_ratio, v.near_plane, v.far_plane);
    return v.position;
}

Fmatrix vision_client::eye_view()
{
    Fmatrix project, view, full;
    view.build_camera_dir(m_view.position, m_view.direction, m_view.normal);
    project.build_projection(m_view.field_of_view, m_view.aspect_ratio, m_view.near_plane, m_view.far_plane);
    full.mul(project, view);
    return full;
}

Perception::Watcher::Rays vision_client::eye_rays() { return {visual().transparency_threshold(), CDB::OPT_CULL}; }

float vision_client::shedule_Scale() const { return (0.f); }
void vision_client::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    if (!object().g_Alive())
        return;

    // What the last look found, then the next one: a whole one, for there are few such eyes.
    visual().update(float(dt) / 1000.f);
    GameFrame::sight.ask(m_eye, Perception::Glance::Whole);
}

bool vision_client::shedule_Needed() { return (true); }
void vision_client::reinit() { visual().reinit(); }
void vision_client::reload(LPCSTR section) { visual().reload(section); }
void vision_client::remove_links(IGameObject* object) { visual().remove_links(object); }

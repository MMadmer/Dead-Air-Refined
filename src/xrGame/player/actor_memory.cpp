////////////////////////////////////////////////////////////////////////////
//	Module 		: actor_memory.cpp
//	Created 	: 15.09.2005
//  Modified 	: 15.09.2005
//	Author		: Dmitriy Iassenev
//	Description : actor memory
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "player/actor_memory.h"
#include "player/Actor.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WeatherFrame.h"

CActorMemory::CActorMemory(CActor* actor) : inherited(actor, 100), m_actor(actor) { VERIFY(m_actor); }
Perception::Notice CActorMemory::eye_notices(IGameObject& object)
{
    return object.cast_entity_alive() ? Perception::Notice::Look : Perception::Notice::Nothing;
}

void CActorMemory::camera(Fvector& position, Fvector& direction, Fvector& normal, float& field_of_view,
    float& aspect_ratio, float& near_plane, float& far_plane)
{
    CCameraBase& camera = *m_actor->cam_Active();
    camera.Get(position, direction, normal);
    field_of_view = deg2rad(camera.pose.fov);
    aspect_ratio = camera.pose.aspect;
    near_plane = .1f;
    far_plane = env::frame().weather.far_plane;
}

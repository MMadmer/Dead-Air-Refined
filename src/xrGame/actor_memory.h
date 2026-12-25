////////////////////////////////////////////////////////////////////////////
//	Module 		: actor_memory.h
//	Created 	: 15.09.2005
//  Modified 	: 15.09.2005
//	Author		: Dmitriy Iassenev
//	Description : actor memory
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "vision_client.h"
#include "ai/perception/eye.h"
#include "xrEngine/Feel_Touch.h"

class CActor;

class CActorMemory : public vision_client
{
private:
    using inherited = vision_client;

private:
    CActor* m_actor;

public:
    CActorMemory(CActor* actor);
    Perception::Notice eye_notices(IGameObject& object) override;
    void camera(Fvector& position, Fvector& direction, Fvector& normal, float& field_of_view,
        float& aspect_ratio, float& near_plane, float& far_plane) override;
};

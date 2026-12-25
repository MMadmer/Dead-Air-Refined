////////////////////////////////////////////////////////////////////////////
//	Module 		: car_memory.h
//	Created 	: 11.06.2007
//  Modified 	: 11.06.2007
//	Author		: Dmitriy Iassenev
//	Description : car memory
////////////////////////////////////////////////////////////////////////////

#include "ai/perception/eye.h"
#include "vision_client.h"
#include "xrEngine/Feel_Touch.h"

#ifndef CAR_MEMORY_H
#define CAR_MEMORY_H

#include "vision_client.h"

class CCar;

class car_memory : public vision_client
{
private:
    using inherited = vision_client;

private:
    float m_fov_deg;
    float m_aspect;
    float m_far_plane;
    Fvector m_view_position;
    Fvector m_view_direction;
    Fvector m_view_normal;

public:
    car_memory(CCar* object);

    void reload(LPCSTR section) override;

    Perception::Notice eye_notices(IGameObject& object) override;
    void camera(Fvector& position, Fvector& direction, Fvector& normal, float& field_of_view,
        float& aspect_ratio, float& near_plane, float& far_plane) override;
    void set_camera(const Fvector& position, const Fvector& direction, const Fvector& normal);
};

#endif // CAR_MEMORY_H

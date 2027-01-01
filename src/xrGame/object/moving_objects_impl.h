////////////////////////////////////////////////////////////////////////////
//	Module 		: moving_objects_impl.h
//	Created 	: 14.05.2007
//  Modified 	: 14.05.2007
//	Author		: Dmitriy Iassenev
//	Description : moving objects implementation dependant inline functions
////////////////////////////////////////////////////////////////////////////

#ifndef MOVING_OBJECTS_IMPL_H
#define MOVING_OBJECTS_IMPL_H

#include "xrCore/Tuning.h"

// configs\engine\passing.ltx
struct GivingWay
{
    float step, ahead, wide, near_end, fastest;

    void Read(const Tuning::Section& in)
    {
        in(step, "step", EPS_L);
        in(ahead, "ahead", EPS_L);
        in(wide, "wide");
        in(near_end, "near");
        in(fastest, "fastest");
    }
};
inline const Tuning::Table<GivingWay> g_giving_way{"engine_giving_way"};

IC bool moving_objects::collided(const IGameObject* object, const Fvector& position, const float& radius) const
{
    return (object->Position().distance_to(position) <= (object->Radius() + radius));
}

#endif // MOVING_OBJECTS_IMPL_H

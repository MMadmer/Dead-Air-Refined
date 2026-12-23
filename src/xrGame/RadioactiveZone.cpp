#include "StdAfx.h"
#include "RadioactiveZone.h"
#include "Level.h"
#include "xrMessages.h"
#include "xrCore/Animation/Bone.hpp"
#include "Actor.h"
#include "game_base_space.h"
#include "Hit.h"
#include "xrEngine/xr_collide_form.h"

CRadioactiveZone::CRadioactiveZone() {}
CRadioactiveZone::~CRadioactiveZone() {}
void CRadioactiveZone::Load(LPCSTR section) { inherited::Load(section); }
bool CRadioactiveZone::BlowoutState()
{
    bool result = inherited::BlowoutState();
    if (!result)
        UpdateBlowout();
    return result;
}

void CRadioactiveZone::Affect(SZoneObjectInfo* O)
{
    float one = 0.1f;
    float tg = Device.fTimeGlobal;

    if (!O->object || O->f_time_affected + one > Device.fTimeGlobal)
        return;

    clamp(O->f_time_affected, tg - (one * 3), tg);

    Fvector dir = {0, 0, 0};
    float power = PowerAt(O->object->Position());

    float impulse = 0.0f;
    if (power < EPS)
    {
        O->f_time_affected = tg;
        return;
    }

    float send_power = power * one;

    while (O->f_time_affected + one < tg)
    {
        CreateHit(O->object->ID(), ID(), dir, send_power, BI_NONE, Fvector().set(0.0f, 0.0f, 0.0f), impulse,
            m_eHitTypeBlowout);
#ifdef DEBUG
//		if(bDebug)
///		Msg( "Zone hit ___   damage = %.4f    Frame=%d ", send_power, Device.dwFrame );
#endif
        O->f_time_affected += one;
    } // while
}

void CRadioactiveZone::feel_touch_new(IGameObject* O)
{
    inherited::feel_touch_new(O);
};

#include "Actor.h"
bool CRadioactiveZone::feel_touch_contact(IGameObject* O)
{
    CActor* A = smart_cast<CActor*>(O);
    if (A)
    {
        if (!((CCF_Shape*)GetCForm())->Contact(O))
            return false;
        return A->feel_touch_on_contact(this);
    }
    else
        return false;
}

void CRadioactiveZone::UpdateWorkload(u32 dt)
{
    inherited::UpdateWorkload(dt);
}

namespace
{
// Distance from a point to the surface of a shape, both in the zone's space: negative inside it.
float distance_to_surface(const CCF_Shape::shape_def& shape, const Fvector& point)
{
    if (shape.type == 0)
        return point.distance_to(shape.data.sphere.P) - shape.data.sphere.R;

    const Fmatrix& box = shape.data.box;
    Fvector local;
    shape.data.ibox.transform_tiny(local, point);
    const float x = (_abs(local.x) - 0.5f) * box.i.magnitude();
    const float y = (_abs(local.y) - 0.5f) * box.j.magnitude();
    const float z = (_abs(local.z) - 0.5f) * box.k.magnitude();
    const Fvector outside{std::max(x, 0.f), std::max(y, 0.f), std::max(z, 0.f)};
    return outside.magnitude() + std::min(std::max({x, y, z}), 0.f);
}
} // namespace

float CRadioactiveZone::PowerAt(const Fvector& point)
{
    const auto& shapes = static_cast<CCF_Shape*>(GetCForm())->Shapes();
    if (shapes.size() < 2)
    {
        Fvector centre;
        XFORM().transform_tiny(centre, GetCForm()->getSphere().P);
        return Power(point.distance_to(centre), Radius());
    }

    Fmatrix to_zone;
    to_zone.invert(XFORM());
    Fvector local;
    to_zone.transform_tiny(local, point);

    const CCF_Shape::shape_def* nearest = nullptr;
    float distance = flt_max;
    for (const auto& shape : shapes)
    {
        const float d = distance_to_surface(shape, local);
        if (d < distance)
        {
            distance = d;
            nearest = &shape;
        }
    }
    if (nearest->type == 0)
        return Power(local.distance_to(nearest->data.sphere.P), nearest->data.sphere.R);

    // A box weakens to its corners, as a zone of one box does.
    const Fmatrix& box = nearest->data.box;
    const float radius =
        0.5f * _sqrt(box.i.square_magnitude() + box.j.square_magnitude() + box.k.square_magnitude());
    return Power(local.distance_to(box.c), radius);
}

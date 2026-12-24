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

float CRadioactiveZone::PowerAt(const Fvector& point)
{
    // A box weakens to its corners.
    const CCF_Shape* form = static_cast<const CCF_Shape*>(GetCForm());
    const Fvector place = form->to_volume(point);
    float distance;
    const Volume::Part* part = form->volume().nearest(place, distance);
    return part ? Power(place.distance_to(part->centre()), part->radius()) : 0.f;
}

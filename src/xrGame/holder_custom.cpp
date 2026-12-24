#include "StdAfx.h"
#include "holder_custom.h"
#include "Actor.h"
#include "Common/world/ControlIntent.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/xr_level_controller.h"

bool CHolderCustom::attach_Actor(CGameObject* actor)
{
    m_owner = actor;
    m_ownerActor = smart_cast<CActor*>(actor);

    return true;
}

void CHolderCustom::detach_Actor()
{
    m_owner = nullptr;
    m_ownerActor = nullptr;
}

EKeyContext CHolderCustom::KeyContext() const { return EKeyContext::Undefined; }

void CHolderCustom::TurnCamera(const ControlIntent& intent)
{
    CCameraBase* camera = Camera();
    const auto turn = [camera](int back, int on, float angle, float pace)
    {
        if (!fis_zero(angle))
            camera->Move(angle < 0.f ? back : on, _abs(angle));
        if (!fis_zero(pace))
            camera->Move(pace < 0.f ? back : on, 0.f, 1.f / _abs(pace));
    };
    turn(kLEFT, kRIGHT, intent.look.x, intent.turn.x);
    turn(kDOWN, kUP, intent.look.y, intent.turn.y);
    turn(kCAM_ZOOM_OUT, kCAM_ZOOM_IN, 0.f, intent.zoom);
}

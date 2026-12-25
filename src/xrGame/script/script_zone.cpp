////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone.cpp
//	Created 	: 10.10.2003
//  Modified 	: 10.10.2003
//	Author		: Dmitriy Iassenev
//	Description : Script zone object
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script/script_zone.h"
#include "object/script_game_object.h"
#include "object/triggers/LevelTriggers.h"
#include "xrScriptEngine/script_callback_ex.h"

#ifdef DEBUG
#include "object/Level.h"
#include "object/debug_renderer.h"
#include "xrEngine/xr_collide_form.h"
#endif

// The scripts of the zone have their turn first: they are ready for who is inside from the beginning.
void CScriptZone::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    LevelTriggers::look(*this);
}

void CScriptZone::entered(IGameObject* thing) { tell(GameObject::eZoneEnter, thing); }
void CScriptZone::left(IGameObject* thing) { tell(GameObject::eZoneExit, thing); }

void CScriptZone::tell(GameObject::ECallbackType event, IGameObject* thing)
{
    CGameObject* object = smart_cast<CGameObject*>(thing);
    if (const auto& listener = callback(event); listener && object)
        listener(lua_game_object(), object->lua_game_object());
}

#ifdef DEBUG
void CScriptZone::OnRender()
{
    if (!bDebug)
        return;
    GEnv.DRender->OnFrameEnd();
    Level().debug_renderer().draw_volume(XFORM(),
        static_cast<const CCF_Shape*>(GetCForm())->volume(), color_xrgb(0, 255, 255));
}
#endif

bool CScriptZone::active_contact(u16 id) const
{
    return std::ranges::any_of(visitors(), [=](const IGameObject* object) { return object->ID() == id; });
}

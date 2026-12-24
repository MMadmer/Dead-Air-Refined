////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone.cpp
//	Created 	: 10.10.2003
//  Modified 	: 10.10.2003
//	Author		: Dmitriy Iassenev
//	Description : Script zone object
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script_zone.h"
#include "script_game_object.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "xrEngine/xr_collide_form.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "game_object_space.h"

#ifdef DEBUG
#include "Level.h"
#include "debug_renderer.h"
#endif

CScriptZone::CScriptZone() {}
CScriptZone::~CScriptZone() {}
void CScriptZone::reinit() { inherited::reinit(); }
bool CScriptZone::net_Spawn(CSE_Abstract* DC)
{
    feel_touch_clear();

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    return (TRUE);
}

void CScriptZone::net_Destroy() { inherited::net_Destroy(); }
void CScriptZone::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    const Fsphere& s = GetCForm()->getSphere();
    Fvector P;
    XFORM().transform_tiny(P, s.P);
    feel_touch_update(P, s.R);
}

void CScriptZone::feel_touch_new(IGameObject* tpObject)
{
    CGameObject* l_tpGameObject = smart_cast<CGameObject*>(tpObject);
    if (!l_tpGameObject)
        return;

    if (const auto& listener = callback(GameObject::eZoneEnter))
        listener(lua_game_object(), l_tpGameObject->lua_game_object());
}

void CScriptZone::feel_touch_delete(IGameObject* tpObject)
{
    CGameObject* l_tpGameObject = smart_cast<CGameObject*>(tpObject);

    if (!l_tpGameObject)
        return;

    if (const auto& listener = callback(GameObject::eZoneExit))
        listener(lua_game_object(), l_tpGameObject->lua_game_object());
}

bool CScriptZone::feel_touch_contact(IGameObject* O) { return (((CCF_Shape*)GetCForm())->Contact(O)); }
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
    for (IGameObject* object : feel_touch)
        if (object->ID() == id)
            return (true);
    return (false);
}

////////////////////////////////////////////////////////////////////////////
// script_game_object_trader.сpp :	функции для торговли и торговцев
//////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "creature/ai/trader/ai_trader.h"
#include "creature/ai/trader/trader_animation.h"

// Whether the model of a trader has such a motion: one it has not is a fatal error to play.
bool CScriptGameObject::has_trader_anim(LPCSTR anim) const
{
    CAI_Trader* const trader = smart_cast<CAI_Trader*>(&object());
    return trader && trader->animation().has_animation(anim);
}
void CScriptGameObject::set_trader_global_anim(LPCSTR anim)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(&object());
    if (!trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot cast sctipt game object to trader!");
        return;
    }
    trader->animation().set_animation(anim);
}
void CScriptGameObject::set_trader_head_anim(LPCSTR anim)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(&object());
    if (!trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot cast sctipt game object to trader!");
        return;
    }
    trader->animation().set_head_animation(anim);
}

void CScriptGameObject::set_trader_sound(LPCSTR sound, LPCSTR anim)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(&object());
    if (!trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot cast sctipt game object to trader!");
        return;
    }
    trader->animation().set_sound(sound, anim);
}

void CScriptGameObject::external_sound_start(LPCSTR sound)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(&object());
    if (!trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot cast sctipt game object to trader!");
        return;
    }
    trader->animation().external_sound_start(sound);
}

void CScriptGameObject::external_sound_stop()
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(&object());
    if (!trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot cast sctipt game object to trader!");
        return;
    }
    trader->animation().external_sound_stop();
}

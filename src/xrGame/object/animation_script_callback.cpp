#include "pch_script.h"

#include "object/animation_script_callback.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/GameObject.h"
#include "xrEngine/game_object_space.h"
#include "Include/xrRender/KinematicsAnimated.h"

BlendRef PlayMotionByParts(
    IKinematicsAnimated* sa, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, void* CallbackParam)
{
    BlendRef ret;
    CMotionDef* md = sa->LL_GetMotionDef(motion_ID);
    if (!md)
        return ret;

    if (md->bone_or_part != BI_NONE)
        return sa->LL_PlayCycle(md->bone_or_part, motion_ID, bMixIn, Callback, CallbackParam);

    for (u16 i = 0; i < MAX_PARTS; ++i)
    {
        const BlendRef blend = sa->LL_PlayCycle(i, motion_ID, bMixIn, Callback, CallbackParam);
        if (blend && !ret)
            ret = blend;
    }
    return ret;
}

BlendRef anim_script_callback::play_cycle(IKinematicsAnimated* sa, const shared_str& anim)
{
    MotionID m = sa->LL_MotionID(anim.c_str());
    R_ASSERT(m.valid());
    CMotionDef* md = sa->LL_GetMotionDef(m);
    R_ASSERT(md);
    // Physical-object startup playback replaces its cycle with Lua-visible cut semantics.
    if (md->StopAtEnd())
    {
        on_end = false;
        on_begin = false;
        is_set = true;
        return PlayMotionByParts(sa, m, FALSE, anim_callback, this);
    }
    else
    {
        on_end = false;
        on_begin = false;
        is_set = false;
        return PlayMotionByParts(sa, m, FALSE, nullptr, nullptr);
    }
}

void anim_script_callback::anim_callback(CBlend* B)
{
    anim_script_callback* ths = ((anim_script_callback*)B->CallbackParam);
    VERIFY(ths);
    VERIFY(ths->is_set);

    ////..............................
    ////..............................
    ////..............................

    ////////////////////BLEND UPDATE//////////////////////////////////////////////

    if (B->timeTotal - B->timeCurrent - END_EPS < B->timeCurrent) // this cool expression sims to work for all cases!
    {
        VERIFY(B->speed > 0.f);
        ths->on_end = true;
    }
    else
    {
        VERIFY(B->speed < 0.f);
        ths->on_begin = true;
    }
}

void anim_script_callback::update(CGameObject& O)
{
    if (!is_set)
        return;
    if (!on_end && !on_begin)
        return;
    O.callback(GameObject::eScriptAnimation)(on_end);
    on_end = false;
    on_begin = false;
}

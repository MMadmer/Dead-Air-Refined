#include "pch_script.h"
#include "ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "ActorEffector.h"
#include "xrEngine/ObjectAnimator.h"

void CAnimatorCamEffectorScriptCB::ProcessIfInvalid(CameraPose& view)
{
    if (m_bAbsolutePositioning)
    {
        view.place(m_objectAnimator->XFORM());
        if (m_fov > 0.0f)
            view.fov = m_fov;
    }
}

bool CAnimatorCamEffectorScriptCB::Valid()
{
    BOOL res = inherited::Valid();
    if (!res && cb_name.size())
    {
        luabind::functor<void> fl;
        R_ASSERT(GEnv.ScriptEngine->functor<void>(cb_name.c_str(), fl));
        fl();
        cb_name = "";
    }
    return res;
}

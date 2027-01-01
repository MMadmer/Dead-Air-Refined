#include "pch_script.h"
#include "xrScriptEngine/script_engine.hpp"
#include "base/named_function.h"
#include "item/ActorEffector.h"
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
        call_named_function(cb_name.c_str(), "the end of a camera effect");
        cb_name = "";
    }
    return res;
}

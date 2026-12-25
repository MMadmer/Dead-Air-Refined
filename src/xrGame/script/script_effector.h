////////////////////////////////////////////////////////////////////////////
//	Module 		: script_effector.h
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script effector class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/PostProcess/PPInfo.hpp"
#include "xrEngine/Effector.h"
#include "xrEngine/EffectorPP.h"

class CScriptEffector : public CEffectorPP
{
public:
    using inherited = CEffectorPP;
    EEffectorPPType m_tEffectorType;

    IC CScriptEffector(int iType, float time);
    ~CScriptEffector() override;
    bool Process(SPPInfo& pp) override;
    virtual bool process(SPPInfo* pp);
    virtual void Add();
    virtual void Remove();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "script/script_effector_inline.h"

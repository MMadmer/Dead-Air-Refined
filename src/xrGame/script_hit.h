////////////////////////////////////////////////////////////////////////////
//	Module 		: script_hit.h
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script hit class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/Feel_Touch.h"


class CScriptGameObject;

class CScriptHit
{
public:
    float m_fPower;
    Fvector m_tDirection;
    shared_str m_caBoneName;
    CScriptGameObject* m_tpDraftsman;
    float m_fImpulse;
    int m_tHitType;

public:
    IC CScriptHit();
    IC CScriptHit(const CScriptHit* tpLuaHit);
    virtual ~CScriptHit();
    IC void set_bone_name(LPCSTR bone_name);
    // The type the script left in the hit, the given one where its number names none.
    ALife::EHitType type(ALife::EHitType otherwise) const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// Whether a script's number is a type of a hit. "dummy" is none.
bool script_hit_type_known(pcstr method, u32 type);

#include "script_hit_inline.h"

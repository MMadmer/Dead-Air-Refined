////////////////////////////////////////////////////////////////////////////
//	Module 		: script_hit.h
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script hit class
////////////////////////////////////////////////////////////////////////////

#pragma once

class CScriptGameObject;
struct SHit;

class CScriptHit
{
public:
    float m_fPower;
    Fvector m_tDirection;
    shared_str m_caBoneName;
    CScriptGameObject* m_tpDraftsman;
    float m_fImpulse;
    int m_tHitType;
    shared_str m_tag; // a word of the script that deals the hit

    // What a handler may give a hit of the game: shares of the full health, N s, letters.
    static constexpr float most_power = 10000.f, most_impulse = 100000.f;
    static constexpr u32 longest_tag = 64;

public:
    IC CScriptHit();
    // A hit of the game, as scripts are shown it.
    CScriptHit(const SHit& hit, CScriptGameObject* draftsman);
    IC CScriptHit(const CScriptHit* tpLuaHit);
    virtual ~CScriptHit();
    IC void set_bone_name(LPCSTR bone_name);
    // The type the script left in the hit, the given one where its number names none.
    ALife::EHitType type(ALife::EHitType otherwise) const;
    // Puts what the script has changed into the hit, within the limits above. What is no number leaves the hit its own, and
    // the name of the first such field comes back.
    pcstr change(SHit& hit) const;
    pcstr tag() const { return m_tag ? m_tag.c_str() : ""; }
    void set_tag(pcstr tag);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// Whether a script's number is a type of a hit. "dummy" is none.
bool script_hit_type_known(pcstr method, u32 type);

#include "object/script_hit_inline.h"

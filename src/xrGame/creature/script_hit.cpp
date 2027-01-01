////////////////////////////////////////////////////////////////////////////
//	Module 		: script_hit.cpp
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script hit class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/script_hit.h"
#include "base/Hit.h"
#include "xrScriptEngine/script_engine.hpp"

namespace
{
// False: what the script has left is no number.
bool put_number(float& own, const float left, const float most)
{
    if (left == own)
        return true;
    if (!std::isfinite(left))
        return false;
    own = std::clamp(left, 0.f, most);
    return true;
}

bool put_direction(Fvector& own, const Fvector& left)
{
    if (left.x == own.x && left.y == own.y && left.z == own.z)
        return true;
    const float length = left.magnitude();
    if (!std::isfinite(length) || length < EPS)
        return false;
    own.div(left, length);
    return true;
}
} // namespace

CScriptHit::CScriptHit(const SHit& hit, CScriptGameObject* const draftsman)
    : m_fPower(hit.power), m_tDirection(hit.dir), m_caBoneName(""), m_tpDraftsman(draftsman), m_fImpulse(hit.impulse),
      m_tHitType(hit.hit_type), m_tag(hit.tag)
{
}

CScriptHit::~CScriptHit() {}

pcstr CScriptHit::change(SHit& hit) const
{
    pcstr wrong = nullptr;
    if (!put_direction(hit.dir, m_tDirection))
        wrong = "direction";
    if (!put_number(hit.impulse, m_fImpulse, most_impulse))
        wrong = "impulse";
    if (!put_number(hit.power, m_fPower, most_power))
        wrong = "power";
    hit.hit_type = type(hit.hit_type);
    hit.tag = m_tag;
    return wrong;
}

void CScriptHit::set_tag(const pcstr tag)
{
    if (tag && xr_strlen(tag) > longest_tag)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "hit : tag : longer than %u letters", longest_tag);
    else
        m_tag = tag;
}

ALife::EHitType CScriptHit::type(ALife::EHitType otherwise) const
{
    return script_hit_type_known("hit : type", u32(m_tHitType)) ? ALife::EHitType(m_tHitType) : otherwise;
}

bool script_hit_type_known(pcstr method, u32 type)
{
    if (type < ALife::eHitTypeMax)
        return true;

    GEnv.ScriptEngine->script_log(LuaMessageType::Error, "%s : there is no type of a hit %d", method, s32(type));
    return false;
}

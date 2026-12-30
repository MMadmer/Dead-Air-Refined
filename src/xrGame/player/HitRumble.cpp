// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/HitRumble.h"

PadShake shake_of(const ALife::EHitType type, const float damage, const float impulse, const float seconds)
{
    // A dose does not hurt: it is the ticking of the dosimeter in the hand.
    if (type == ALife::eHitTypeRadiation)
        return {.light = 0.08f, .seconds = 0.15f};
    PadShake shake{.seconds = seconds};
    // The least of the hits, such as a breath of gas, are felt too.
    shake.light = clampr(damage, 0.f, 1.f);
    shake.light *= shake.light < 0.01f ? 100.f : 10.f;

    switch (type)
    {
    case ALife::eHitTypeShock: return shake;
    case ALife::eHitTypeBurn:
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeChemicalBurn:
    case ALife::eHitTypeTelepatic:
        if (damage < 0.01f)
            return shake;
        break;
    default: break;
    }
    const float push = clampr(impulse, 0.f, 1.f);
    if (fis_zero(push))
        shake.heavy = shake.light;
    else
        shake.heavy = push >= 1.f ? 0.1f : push >= 0.1f ? push / 5.f : push;
    return shake;
}

PadShake BlastRumble::begin(const PadShake& blast, const float now)
{
    m_light = std::min(blast.light, 1.f);
    m_seconds = blast.seconds;
    m_begun = now;
    m_next = now + every;
    return {.heavy = blast.heavy, .light = blast.light, .seconds = std::min(blast.seconds, stroke)};
}

std::optional<PadShake> BlastRumble::next(const float now)
{
    if (m_seconds <= 0.f || now < m_next)
        return std::nullopt;
    const float share = 1.f - (now - m_begun) / m_seconds;
    if (share <= 0.f)
    {
        m_seconds = 0.f;
        return std::nullopt;
    }
    m_next = now + every;
    return PadShake{.light = m_light * share, .seconds = stroke};
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/HitRumble.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\gamepad_feel.ltx
struct GamepadHitData
{
    float dose, dose_seconds;
    float of_damage, faint, of_faint;
    float strong_push, push_part, whole_push;

    void Read(const Tuning::Section& in)
    {
        in(dose, "dose");
        in(dose_seconds, "dose_seconds");
        in(of_damage, "of_damage");
        in(faint, "faint");
        in(of_faint, "of_faint");
        in(strong_push, "strong_push");
        in(push_part, "push_part", EPS);
        in(whole_push, "whole_push");
    }
};
const Tuning::Table<GamepadHitData> g_gamepad_hit{"engine_gamepad_hit"};

struct GamepadBlastData
{
    float every, stroke;

    void Read(const Tuning::Section& in)
    {
        in(every, "every");
        in(stroke, "stroke");
    }
};
const Tuning::Table<GamepadBlastData> g_gamepad_blast{"engine_gamepad_blast"};
} // namespace

PadShake shake_of(const ALife::EHitType type, const float damage, const float impulse, const float seconds)
{
    const GamepadHitData& feel = *g_gamepad_hit;
    // A dose does not hurt: it is the ticking of the dosimeter in the hand.
    if (type == ALife::eHitTypeRadiation)
        return {.light = feel.dose, .seconds = feel.dose_seconds};
    PadShake shake{.seconds = seconds};
    // The least of the hits, such as a breath of gas, are felt too.
    shake.light = clampr(damage, 0.f, 1.f);
    shake.light *= shake.light < feel.faint ? feel.of_faint : feel.of_damage;

    switch (type)
    {
    case ALife::eHitTypeShock: return shake;
    case ALife::eHitTypeBurn:
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeChemicalBurn:
    case ALife::eHitTypeTelepatic:
        if (damage < feel.faint)
            return shake;
        break;
    default: break;
    }
    const float push = clampr(impulse, 0.f, 1.f);
    if (fis_zero(push))
        shake.heavy = shake.light;
    else
        shake.heavy = push >= 1.f ? feel.whole_push : push >= feel.strong_push ? push / feel.push_part : push;
    return shake;
}

PadShake BlastRumble::begin(const PadShake& blast, const float now)
{
    m_light = std::min(blast.light, 1.f);
    m_seconds = blast.seconds;
    m_begun = now;
    m_next = now + g_gamepad_blast->every;
    return {.heavy = blast.heavy, .light = blast.light, .seconds = std::min(blast.seconds, g_gamepad_blast->stroke)};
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
    m_next = now + g_gamepad_blast->every;
    return PadShake{.light = m_light * share, .seconds = g_gamepad_blast->stroke};
}

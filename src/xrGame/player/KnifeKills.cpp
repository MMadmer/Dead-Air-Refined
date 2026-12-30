// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/KnifeKills.h"

namespace
{
constexpr pcstr sides[] = {"behind", "front", "left", "right"};
constexpr pcstr men[] = {"calm", "alert", "low"};
static_assert(std::size(men) == size_t(KnifeKill::Man::Count));

template <size_t Count>
int index_of(const pcstr (&names)[Count], pcstr name)
{
    for (size_t i = 0; i < Count; ++i)
    {
        if (!xr_strcmp(names[i], name))
            return int(i);
    }
    return -1;
}

template <typename Take>
void each_item(pcstr list, Take&& take)
{
    string256 item;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        take(_GetItem(list, i, item));
}
} // namespace

float KnifeKill::Heading(Side side)
{
    switch (side)
    {
    case Side::Front: return PI;
    case Side::Left: return -PI_DIV_2;
    case Side::Right: return PI_DIV_2;
    default: return 0.f;
    }
}

KnifeKill::Side KnifeKill::SideOf(const Fvector& ahead, const Fvector& way)
{
    const float along = ahead.dotproduct(way), across = ahead.z * way.x - ahead.x * way.z;
    if (std::abs(along) >= std::abs(across))
        return along > 0.f ? Side::Behind : Side::Front;
    // Who goes to his right comes from his left.
    return across > 0.f ? Side::Left : Side::Right;
}

KnifeKill::Side KnifeKill::Mirrored(Side side)
{
    return side == Side::Left ? Side::Right : side == Side::Right ? Side::Left : side;
}

bool KnifeKills::LoadKill(const CInifile& settings, pcstr section, KnifeKill& kill) const
{
    string128 of_man, clip;
    strconcat(of_man, section, "_man");
    strconcat(clip, "anm_", section + (strstr(section, "knife_") == section ? xr_strlen("knife_") : 0));
    if (!settings.section_exist(section) || !kill.motion.Load(settings, section) || !kill.man.Load(settings, of_man))
        return false;

    const int side = index_of(sides, settings.r_string(section, "side"));
    each_item(settings.r_string(section, "man"), [&](pcstr name) {
        if (const int man = index_of(men, name); man >= 0)
            kill.men |= u8(1 << man);
    });
    each_item(settings.r_string(section, "enters"), [&](pcstr moment) { kill.enters.push_back(float(atof(moment))); });
    each_item(settings.r_string(section, "wound"), [&](pcstr bone) { kill.wounds.emplace_back(bone); });
    kill.name = section;
    kill.hands = clip;
    kill.side = KnifeKill::Side(_max(side, 0));
    kill.distance = settings.r_float(section, "distance");
    kill.lets_go = settings.r_float(section, "lets_go");
    const Fvector2 look = settings.r_fvector2(section, "look");
    kill.look = {deg2rad(look.x), deg2rad(look.y)};

    const bool whole = side >= 0 && kill.men && kill.enters.size() && kill.enters.size() == kill.wounds.size() &&
        std::ranges::is_sorted(kill.enters) && kill.enters.back() <= kill.lets_go && kill.lets_go <= kill.motion.Seconds() &&
        kill.distance > 0.f;
    if (!whole)
        Msg("! [%s] is no kill: see to its side, man, distance, enters, wound and lets_go", section);
    return whole;
}

void KnifeKills::Load(const CInifile& settings)
{
    constexpr pcstr common = "knife_kills";
    m_kills.clear();
    m_last = nullptr;
    if (!settings.section_exist(common) || !settings.r_bool(common, "enabled"))
        return;
    hands = settings.r_string(common, "hands");
    reach = settings.r_float(common, "reach");
    aside = deg2rad(settings.r_float(common, "aside"));
    steps = settings.r_float(common, "steps");
    comes_in = settings.r_float(common, "comes_in");
    low_neck = settings.r_float(common, "low_neck");
    lying_neck = settings.r_float(common, "lying_neck");
    power = settings.r_float(common, "power");
    impulse = settings.r_float(common, "impulse");

    string128 name;
    pcstr const names = settings.r_string(common, "kills");
    for (int i = 0, count = _GetItemCount(names); i < count; ++i)
    {
        KnifeKill kill;
        if (LoadKill(settings, _GetItem(names, i, name), kill))
            m_kills.push_back(std::move(kill));
    }
}

xr_vector<const KnifeKill*> KnifeKills::Choose(KnifeKill::Side side, KnifeKill::Man man, float chance) const
{
    xr_vector<const KnifeKill*> fit;
    for (const KnifeKill& kill : m_kills)
    {
        if (&kill != m_last && kill.Fits(side, man))
            fit.push_back(&kill);
    }
    if (!fit.empty())
        std::ranges::rotate(fit, fit.begin() + _min(size_t(clampr(chance, 0.f, 1.f) * float(fit.size())), fit.size() - 1));
    if (m_last && m_last->Fits(side, man))
        fit.push_back(m_last);
    return fit;
}

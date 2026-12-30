// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/KnifeKills.h"

#include "player/BodyClips.h"
#include "Include/xrRender/Kinematics.h"

#include <cstdlib>

namespace
{
constexpr pcstr common = "knife_kills";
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

gore::Stab KnifeKill::Blow::On(IKinematics& model, bool mirrored) const
{
    if (!mirrored)
        return {model.LL_BoneID(wound), at, out, flow};
    xr_string other = wound.c_str();
    for (const auto& [side, turned] : {std::pair{"_l_", "_r_"}, {"_r_", "_l_"}})
    {
        if (const size_t found = other.find(side); found != xr_string::npos)
        {
            other.replace(found, xr_strlen(side), turned);
            break;
        }
    }
    return {model.LL_BoneID(other.c_str()), {at.x, -at.y, at.z}, {out.x, -out.y, out.z}, flow};
}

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

KnifeKills::KnifeKills() = default;
KnifeKills::~KnifeKills() = default;

bool KnifeKills::LoadKill(const CInifile& settings, pcstr section, KnifeKill& kill) const
{
    string128 clip;
    strconcat(clip, "anm_", section + (strstr(section, "knife_") == section ? xr_strlen("knife_") : 0));
    if (!settings.section_exist(section) || !kill.motion.Load(settings, section))
        return false;
    const std::optional<u32> of_man = m_men->Find(section);
    if (!of_man)
    {
        Msg("! [%s] is no kill: there is no motion of the man by that name", section);
        return false;
    }
    kill.men_clips = m_men.get();
    kill.man_clip = *of_man;
    xr_vector<Fmatrix> begins(m_men->Bones().size());
    m_men->Pose(kill.man_clip, 0.f, false, begins);
    kill.man_hips = begins.front().c;

    const int side = index_of(sides, settings.r_string(section, "side"));
    each_item(settings.r_string(section, "man"), [&](pcstr name) {
        if (const int man = index_of(men, name); man >= 0)
            kill.men |= u8(1 << man);
    });
    // What each blow has of a key; `count` of the blows that have it.
    const auto each_blow = [&](pcstr key, auto&& take) {
        size_t count = 0;
        if (!settings.line_exist(section, key))
            return count;
        each_item(settings.r_string(section, key), [&](pcstr word) {
            if (count == kill.blows.size())
                kill.blows.emplace_back();
            take(kill.blows[count++], word);
        });
        return count;
    };
    const auto place = [](Fvector& of, pcstr word) {
        for (float* const number : {&of.x, &of.y, &of.z})
        {
            char* end;
            *number = std::strtof(word, &end);
            word = *end ? end + 1 : end;
        }
    };
    const size_t counts[]{
        each_blow("enters", [](KnifeKill::Blow& blow, pcstr moment) { blow.enters = float(atof(moment)); }),
        each_blow("leaves", [](KnifeKill::Blow& blow, pcstr moment) { blow.leaves = float(atof(moment)); }),
        each_blow("wound", [](KnifeKill::Blow& blow, pcstr bone) { blow.wound = bone; }),
        each_blow("wound_at", [&](KnifeKill::Blow& blow, pcstr at) { place(blow.at, at); }),
        each_blow("wound_out", [&](KnifeKill::Blow& blow, pcstr out) { place(blow.out, out); }),
        each_blow("wound_flow", [](KnifeKill::Blow& blow, pcstr flow) { blow.flow = clampr(float(atof(flow)), 0.f, 1.f); }),
    };
    kill.name = section;
    kill.hands = clip;
    kill.side = KnifeKill::Side(_max(side, 0));
    kill.distance = settings.r_float(section, "distance");
    kill.lets_go = settings.r_float(section, "lets_go");
    const Fvector2 look = settings.r_fvector2(section, "look");
    kill.look = {deg2rad(look.x), deg2rad(look.y)};

    const bool whole = side >= 0 && kill.men && kill.blows.size() &&
        std::ranges::all_of(counts, [&](size_t count) { return count == kill.blows.size(); }) &&
        std::ranges::is_sorted(kill.blows, {}, &KnifeKill::Blow::enters) &&
        std::ranges::all_of(kill.blows, [&](const KnifeKill::Blow& blow) { return blow.enters <= blow.leaves && blow.leaves <= kill.lets_go; }) &&
        kill.lets_go <= kill.motion.Seconds() &&
        kill.distance > 0.f;
    if (!whole)
        Msg("! [%s] is no kill: see to its side, man, distance, enters, leaves, wound, wound_at, wound_out, wound_flow and lets_go", section);
    return whole;
}

void KnifeKills::Load(const CInifile& settings)
{
    std::unique_ptr<BodyClips> clips;
    if (settings.section_exist(common) && settings.r_bool(common, "enabled"))
    {
        clips = std::make_unique<BodyClips>();
        if (!settings.line_exist(common, "men") || !clips->Load(settings.r_string(common, "men")))
            clips.reset();
    }
    Load(settings, std::move(clips));
}

void KnifeKills::Load(const CInifile& settings, std::unique_ptr<BodyClips> men)
{
    m_kills.clear();
    m_last = nullptr;
    m_men = std::move(men);
    if (!m_men)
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

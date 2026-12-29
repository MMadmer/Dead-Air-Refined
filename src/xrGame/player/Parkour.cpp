// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/Parkour.h"

#include <algorithm>
#include <iterator>
#include <span>

namespace
{
constexpr pcstr main_section = "parkour";
constexpr pcstr approach_names[]{"stand", "walk", "run"};
constexpr pcstr sign_names[]{"left_foot", "right_foot", "left_palm", "right_palm", "cloth", "effort_soft", "effort_medium",
    "effort_hard", "breath"};
static_assert(std::size(sign_names) == size_t(ParkourMove::Sign::Count));

constexpr float near_enough = 1.15f; // of the distance the motion is written for
constexpr float steps_up_to_it = 0.35f; // metres who does not run goes to it before it begins
constexpr float slowest = 0.8f, fastest = 1.25f; // of the pace of the rows
constexpr float shallowest_top = 0.3f; // metres: he stays on nothing thinner
constexpr float eye_of[]{1.656f, 1.38f, 1.1f}; // of a man of each stance
constexpr float breath_left = 0.02f; // of the stamina: nobody spends the last of it

constexpr u32 bit(Parkour::Approach approach) { return 1u << u32(approach); }

xr_vector<shared_str> words(const CInifile& settings, pcstr section, pcstr line)
{
    xr_vector<shared_str> found;
    if (!settings.line_exist(section, line))
        return found;
    pcstr const all = settings.r_string(section, line);
    if (!all)
        return found;
    string256 word;
    for (int i = 0, count = _GetItemCount(all); i < count; ++i)
        found.emplace_back(_GetItem(all, i, word));
    return found;
}

Fvector2 read_pair(const CInifile& settings, pcstr section, pcstr line)
{
    const bool there = settings.line_exist(section, line) && settings.r_string(section, line);
    return there ? settings.r_fvector2(section, line) : Fvector2{0.f, 0.f};
}

LookLimit read_look(const CInifile& settings, pcstr section)
{
    constexpr Fvector2 otherwise{30.f, 60.f}; // degrees
    const Fvector2 most = settings.line_exist(section, "look") ? read_pair(settings, section, "look") : otherwise;
    return {deg2rad(clampr(most.x, 0.f, 180.f)), deg2rad(clampr(most.y, 0.f, 90.f))};
}

std::optional<size_t> index_of(std::span<const pcstr> names, const shared_str& name)
{
    const auto found = std::ranges::find_if(names, [&](pcstr known) { return name == known; });
    return found == names.end() ? std::nullopt : std::optional(size_t(found - names.begin()));
}
} // namespace

bool Parkour::Load(const CInifile& settings, pcstr section, ParkourMove& move) const
{
    move.name = section;
    if (!move.motion.Load(settings, section))
        return false;
    for (const shared_str& word : words(settings, section, "approach"))
    {
        const auto approach = index_of(approach_names, word);
        if (!approach)
        {
            Msg("! [%s] approach: %s is not known", section, word.c_str());
            return false;
        }
        move.approaches |= bit(Approach(*approach));
    }
    const Fvector2 heights = read_pair(settings, section, "heights"), stamina = read_pair(settings, section, "stamina");
    move.lowest = heights.x;
    move.highest = heights.y;
    move.stamina = stamina.x;
    move.stamina_by_weight = stamina.y;
    move.deepest = settings.read_if_exists<float>(section, "deepest", 0.f);
    move.speed = settings.read_if_exists<float>(section, "speed", 0.f);
    move.hands = shared_str(settings.read_if_exists<pcstr>(section, "hands", ""));
    move.look = read_look(settings, section);
    if (!move.approaches || move.highest <= move.lowest || _min(move.stamina, move.stamina_by_weight) < 0.f)
    {
        Msg("! [%s] the motion has no approach, no heights or a cost below nothing", section);
        return false;
    }
    if (move.motion.GoesOver() && move.motion.Behind(0.f) > Obstacle::last_spot)
    {
        Msg("! [%s] the motion ends more than %.1f m behind the obstacle", section, Obstacle::last_spot);
        return false;
    }

    const xr_vector<shared_str> events = words(settings, section, "events");
    for (size_t i = 0; i + 2 < events.size(); i += 3)
    {
        const auto sign = index_of(sign_names, events[i + 1]);
        if (!sign)
        {
            Msg("! [%s] events: %s is not known", section, events[i + 1].c_str());
            continue;
        }
        move.events.push_back({float(atof(events[i].c_str())) / move.motion.Seconds(), ParkourMove::Sign(*sign),
            float(atof(events[i + 2].c_str()))});
    }
    std::ranges::sort(move.events, {}, &ParkourMove::Event::share);
    return true;
}

void Parkour::Load(const CInifile& settings)
{
    *this = {};
    if (!settings.section_exist(main_section) || !settings.read_if_exists<bool>(main_section, "enabled", true))
        return;
    const auto number = [&](pcstr line, float otherwise) {
        return settings.read_if_exists<float>(main_section, line, otherwise);
    };
    for (const shared_str& name : words(settings, main_section, "motions"))
    {
        ParkourMove move;
        if (!Load(settings, name.c_str(), move))
            continue;
        lowest = _min(lowest, move.lowest);
        highest = _max(highest, move.highest);
        if (move.motion.GoesOver())
            behind = _max(behind, move.motion.Behind(0.f));
        m_moves.push_back(std::move(move));
    }
    hands = shared_str(settings.read_if_exists<pcstr>(main_section, "hands", ""));
    m_run_from = number("run_from", m_run_from);
    m_walk_from = number("walk_from", m_walk_from);
    m_waits = number("waits", m_waits);
    const Fvector2 steps = read_pair(settings, main_section, "steps_by_itself");
    m_step_from = steps.x;
    m_step_to = steps.y;
    m_step_stamina = number("steps_stamina", m_step_stamina);
    holds_on_from = number("holds_on_from", holds_on_from);
    down_most = number("down_most", down_most);
    m_heavy_slower = number("heavy_slower", m_heavy_slower);
    m_tired_slower = number("tired_slower", m_tired_slower);

    const shared_str slide = shared_str(settings.read_if_exists<pcstr>(main_section, "slide", ""));
    if (!slide.size() || !m_slide.motion.Load(settings, slide.c_str()))
        return;
    const Fvector2 stamina = read_pair(settings, slide.c_str(), "stamina");
    m_slide.stamina = stamina.x;
    m_slide.stamina_by_weight = stamina.y;
    m_slide.look = read_look(settings, slide.c_str());
    m_slide.from = number("slide_from", m_slide.from);
    m_slide.push = number("slide_push", m_slide.push);
    m_slide.friction = number("slide_friction", m_slide.friction);
    m_slide.ends = number("slide_ends", m_slide.ends);
    m_slide.longest = number("slide_longest", m_slide.longest);
}

Parkour::Approach Parkour::ApproachAt(float speed) const
{
    return speed >= m_run_from ? Approach::Run : speed >= m_walk_from ? Approach::Walk : Approach::Stand;
}

float Parkour::Reach(float speed, bool by_itself) const
{
    const Approach approach = ApproachAt(speed);
    float farthest = 0.f;
    for (const ParkourMove& move : m_moves)
    {
        if ((move.approaches & bit(approach)) && (!by_itself || !move.hands.size()))
            farthest = _max(farthest, move.motion.Distance());
    }
    const float waits = approach == Approach::Stand ? 0.f : speed * (by_itself ? looks_every : m_waits);
    if (approach == Approach::Run)
        return farthest * near_enough + waits;
    return farthest + waits + (by_itself ? 0.f : steps_up_to_it);
}

std::optional<Parkour::Choice> Parkour::Fit(const ParkourMove& move, const Obstacle& obstacle, const Asker& asker) const
{
    const bool over = move.motion.GoesOver();
    if (obstacle.top < move.lowest || obstacle.top > move.highest || (asker.by_itself && move.hands.size()))
        return {};
    if (over ? !obstacle.ends || obstacle.depth > move.deepest : !obstacle.on_top || obstacle.depth < shallowest_top)
        return {};
    const std::optional<Obstacle::Spot> down = obstacle.Behind(over ? move.motion.Behind(obstacle.depth) : 0.f);
    if (over && !down)
        return {};
    // Who only walks on is not led over an edge deeper than he steps up.
    if (asker.by_itself && obstacle.ends && (!down || down->floor < -m_step_to))
        return {};

    Choice choice;
    choice.move = &move;
    choice.way = obstacle.way;
    choice.stamina = (move.stamina + move.stamina_by_weight * asker.weight) * (asker.by_itself ? m_step_stamina : 1.f);
    if (asker.stamina < choice.stamina * asker.costs + breath_left)
        return {};

    const float written = move.motion.Distance();
    const float farthest = move.speed > 0.f ? written * near_enough : written + steps_up_to_it;
    if (obstacle.distance > farthest)
    {
        if (asker.speed < m_walk_from)
            return {};
        choice.after = (obstacle.distance - (move.speed > 0.f ? written : farthest)) / asker.speed;
        if (choice.after > m_waits)
            return {};
    }

    choice.ends = over ? down->stance : *obstacle.on_top;
    choice.place = {
        .distance = obstacle.distance,
        .top = obstacle.top,
        .depth = over ? obstacle.depth : _min(obstacle.depth, obstacle.holds + ObstacleMotion::from_far_edge),
        .beyond = over ? ObstacleMotion::DownTo(down->floor, obstacle.top) : 0.f,
        .headroom = obstacle.headroom,
        .ends_at = eye_of[u32(choice.ends)],
        .entered = move.speed > 0.f ? move.motion.Enters(obstacle.distance) : 0.f,
    };
    const float pace = move.speed > 0.f ? clampr(asker.speed / move.speed, slowest, fastest) : 1.f;
    ObstacleMotion::Place begins = choice.place;
    begins.distance = _min(begins.distance, farthest);
    choice.seconds = move.motion.Seconds(begins) / pace * (1.f + m_heavy_slower * _min(asker.weight, 1.f)) *
        (1.f + m_tired_slower * (1.f - asker.stamina));
    return choice;
}

std::optional<Parkour::Choice> Parkour::Choose(const Obstacle& obstacle, const Asker& asker) const
{
    // Who runs up to what is not taken on the run stops before it.
    for (int approach = int(ApproachAt(asker.speed)); approach >= 0; --approach)
    {
        for (const ParkourMove& move : m_moves)
        {
            if (!(move.approaches & bit(Approach(approach))))
                continue;
            if (const auto choice = Fit(move, obstacle, asker))
                return choice;
        }
    }
    return {};
}

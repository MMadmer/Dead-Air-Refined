// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/pack.h"
#include "xrNet/Text.h"

namespace Pack
{
namespace
{
struct KnownWay
{
    std::string_view name;
    Way way;
};

constexpr KnownWay known_ways[] = {
    {"front", Way::front},
    {"behind", Way::behind},
    {"side", Way::side},
    {"ring", Way::ring},
};

// The free steps of the ring, taken from the front to the back on either side.
class Ring
{
    float m_step;
    float m_right;
    float m_left;

    static bool free(float turn) { return turn < PI && !fsimilar(turn, PI, PI / 60.f); }

    float take(float& turn)
    {
        const float taken = turn;
        turn += m_step;
        return taken;
    }

public:
    explicit Ring(size_t attackers) : m_step(PI_MUL_2 / attackers), m_right(m_step), m_left(m_step) {}

    // Its own side while that has a free step, else the other one.
    float next(bool on_right)
    {
        const bool right = on_right ? free(m_right) : !free(m_left);
        return right ? take(m_right) : -take(m_left);
    }
};
} // namespace

bool read(const RowText::Row& row, Role& role, xr_string& mistake)
{
    role = {};
    role.name = row.name;

    std::string_view rest = row.words ? row.words : "";
    if (!Net::ReadNumber(RowText::next(rest, ','), role.priority))
    {
        mistake = "a row begins with its priority, a whole number";
        return false;
    }

    const std::string_view way = RowText::next(rest, ',');
    const auto found = std::ranges::find(known_ways, way, &KnownWay::name);
    if (found == std::end(known_ways))
    {
        mistake = RowText::sentence("no such way: \"", way, "\"");
        return false;
    }
    role.way = found->way;

    const std::string_view whom = RowText::next(rest, ',');
    role.farthest = whom == "farthest";
    if (!role.farthest && whom != "nearest")
    {
        mistake = "a role is given to the nearest or to the farthest";
        return false;
    }

    if (rest.empty() || (Net::ReadNumber(rest, role.count) && role.count))
        return true;
    mistake = "a role ends with how many take it, a whole number above 0";
    return false;
}

u16 leader_of(std::span<const Body> bodies, u16 named)
{
    u16 leader = no_id;
    for (const Body& body : bodies)
    {
        if (!body.alive)
            continue;
        if (body.id == named)
            return named;
        leader = std::min(leader, body.id);
    }
    return leader;
}

void order_by_distance(std::span<Body> bodies, const Fvector& place)
{
    std::ranges::sort(bodies, [&place](const Body& left, const Body& right) {
        const float to_left = left.position.distance_to(place);
        const float to_right = right.position.distance_to(place);
        return to_left != to_right ? to_left < to_right : left.id < right.id;
    });
}

void share_approaches(
    std::span<Body> attackers, const Fvector& enemy, std::span<const Role> roles, xr_vector<Approach>& approaches)
{
    approaches.clear();
    if (attackers.empty())
        return;

    order_by_distance(attackers, enemy);

    float ahead, pitch;
    Fvector().sub(enemy, attackers.front().position).getHP(ahead, pitch);

    Ring ring(attackers.size());
    std::span<const Body> left = attackers;
    for (const Role& role : roles)
    {
        for (u32 given = 0; !left.empty() && (!role.count || given < role.count); ++given)
        {
            const Body& body = role.farthest ? left.back() : left.front();
            left = role.farthest ? left.first(left.size() - 1) : left.subspan(1);

            float heading, unused;
            Fvector().sub(enemy, body.position).getHP(heading, unused);
            const bool on_right = angle_normalize_signed(heading - ahead) > 0;

            float turn = 0.f;
            switch (role.way)
            {
            case Way::front: break;
            case Way::behind: turn = PI; break;
            case Way::side: turn = on_right ? PI_DIV_2 : -PI_DIV_2; break;
            case Way::ring: turn = ring.next(on_right); break;
            }
            approaches.push_back({body.id, &role, Fvector().setHP(ahead + turn, pitch)});
        }
    }
}
} // namespace Pack

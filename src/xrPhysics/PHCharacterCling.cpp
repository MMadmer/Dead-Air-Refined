// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Over walls and along ceilings: the up of a character is that of the surface it holds on to.
#include "StdAfx.h"
#include "PHCharacter.h"

#include "Solver/SolverWalker.h"

namespace
{
// configs\engine\on_feet.ltx
struct OnFeetCling
{
    float patience, turns, under_foot;
    float feels_with, feels_under, feels_back; // radii of the foot

    void Read(const Tuning::Section& in)
    {
        in(patience, "patience", 0.f);
        in(turns, "turns", 0.f);
        in(under_foot, "under_foot");
        in(feels_with, "feels_with", 0.01f);
        in(feels_under, "feels_under", 0.f);
        in(feels_back, "feels_back", 0.f);
    }
};
const Tuning::Table<OnFeetCling> g_on_feet_cling{"engine_on_feet_cling"};

constexpr Fvector world_up{0.f, 1.f, 0.f};
} // namespace

void CPHCharacter::SetClinging(bool v)
{
    if (m_clings == v)
        return;
    m_clings = v;
    m_let_go = 0.f;
    Enable(); // it may have come to rest where it holds on to nothing any more
}

bool CPHCharacter::Upright() const { return m_frame.up.dotproduct(world_up) >= 1.f; }

void CPHCharacter::Cling()
{
    Fvector up = world_up;
    if (!m_clings || FindSurface(up))
        m_let_go = 0.f;
    else if (m_let_go < g_on_feet_cling->patience)
    {
        m_let_go += fixed_step;
        return;
    }
    TurnUp(up);
}

// Of what it stands at, that which stands in its way comes before that under its foot. Past an edge there is nothing it
// stands at, and the surface goes on under the foot or back beneath it.
bool CPHCharacter::FindSurface(Fvector& normal) const
{
    const OnFeetCling& cling = *g_on_feet_cling;
    const Fvector way = Will().normalize_safe();
    float least = flt_max;
    for (const Contact& contact : m_held)
    {
        if (contact.loose || contact.zone == Zone::head)
            continue;
        const float worth = contact.normal.dotproduct(way) - m_frame.height(contact.normal) * cling.under_foot;
        if (worth < least)
        {
            least = worth;
            normal = contact.normal;
        }
    }
    if (least < flt_max)
        return true;
    if (JumpState())
        return false;

    const float slim = m_radius * cling.feels_with;
    Solver::Touch met;
    bool found = m_walker->feel(m_center, Fvector().mul(m_frame.up, -cling.feels_under * m_radius), slim, met);
    if (!found)
    {
        Fvector beneath = Fvector().mad(m_center, m_frame.up, -cling.feels_under * m_radius);
        const Fvector goes = m_frame.flat(Borne(m_frame.velocity));
        const Fvector ahead = goes.square_magnitude() > EPS ? Fvector().normalize(goes) : m_frame.forward;
        found = m_walker->feel(beneath.mad(ahead, slim), Fvector().mul(ahead, -cling.feels_back * m_radius), slim, met);
    }
    if (found)
        normal = met.normal;
    return found;
}

// About the middle of the foot, which stays where it is.
void CPHCharacter::TurnUp(const Fvector& up)
{
    const float most = g_on_feet_cling->turns * fixed_step;
    const Fvector was = m_frame.up;
    const float cosine = was.dotproduct(up);
    Fvector turned = up;
    if (const float angle = acosf(std::clamp(cosine, -1.f, 1.f)); angle > most)
    {
        // Straight over, it goes the way it looks.
        Fvector side = Fvector().mad(up, was, -cosine);
        if (side.square_magnitude() < EPS)
            side = m_frame.forward;
        turned.mul(was, _cos(most)).mad(side.normalize(), _sin(most)).normalize();
    }
    m_frame.turn_to(turned);
    m_frame.position.mad(m_center, m_frame.up, -m_radius);
    m_walker->stand(m_frame.position, m_frame.up);
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "ContactEvents.h"

#include "IPhysicsShellHolder.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

#include "xrCDB/xr_area.h"

namespace
{
const SPHContactOwner* owner_of(const Solver::World& bodies, const Solver::Touch::Side& side)
{
    return side.body == Solver::BodyId::none ? nullptr :
                                               static_cast<const SPHContactOwner*>(bodies.owner(side.body));
}

SPHContactSide contact_side(const Solver::Touch::Side& side, const SPHContactOwner* owner)
{
    SPHContactSide told;
    told.shape = side.body != Solver::BodyId::none;
    if (owner)
    {
        told.holder = owner->holder;
        told.character = owner->character;
    }
    told.material = GMLib.GetMaterialByIdx(side.material);
    told.material_idx = side.material;
    told.bone = side.bone;
    return told;
}
} // namespace

void CPHContactEvents::pass_on(const Touched& met) { met.holder->enable_notificate(); }

void CPHContactEvents::add(const Solver::World& bodies)
{
    CDB::TRI* const level = ph_world->ObjectSpace().GetStaticTris();
    xr_vector<IPhysicsShellHolder*> touched;
    for (const Solver::Touch& touch : bodies.touches())
    {
        const SPHContactOwner* const owners[2]{owner_of(bodies, touch.first), owner_of(bodies, touch.second)};
        const Solver::Touch::Side* const sides[2]{&touch.first, &touch.second};
        for (const int own : {1, 0})
        {
            if (!owners[own])
                continue;
            const int other = 1 - own;
            const Fvector normal = own ? Fvector().invert(touch.normal) : touch.normal;
            if (!owners[own]->listeners.empty())
            {
                const SPHContactEvent contact{.own = contact_side(*sides[own], owners[own]),
                    .other = contact_side(*sides[other], owners[other]), .point = touch.point, .normal = normal,
                    .depth = touch.depth, .energy = touch.energy, .other_energy = sides[other]->energy,
                    .own_middle = sides[own]->middle};
                for (ContactEventFun* listener : owners[own]->listeners)
                    add(listener, contact);
            }
            if (owners[own]->level_listener && sides[other]->body == Solver::BodyId::none)
                add(owners[own]->level_listener,
                    SPHLevelContact{.triangle = level + touch.triangle, .body = contact_side(*sides[own], owners[own]),
                        .point = touch.point, .normal = normal, .depth = touch.depth, .impact = sides[own]->impact});
            if (owners[own]->holder && !owners[own]->element && !owners[own]->character &&
                std::ranges::find(touched, owners[own]->holder) == touched.end())
                touched.push_back(owners[own]->holder);
        }
    }
    for (IPhysicsShellHolder* holder : touched)
        m_kept.push_back(Touched{holder});
}

void CPHContactEvents::tell()
{
    // A listener may move the world on: what is met then is told after what is being told now.
    if (m_telling)
        return;
    m_telling = true;
    while (!m_kept.empty())
    {
        m_told.swap(m_kept);
        for (const Event& event : m_told)
            std::visit([](const auto& met) { pass_on(met); }, event);
        m_told.clear();
    }
    m_telling = false;
}

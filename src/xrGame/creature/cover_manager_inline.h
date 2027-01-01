////////////////////////////////////////////////////////////////////////////
//	Module 		: cover_manager_inline.h
//	Created 	: 24.03.2004
//  Modified 	: 24.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Cover manager class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/cover_point.h"
#include "creature/cover_tree.h"
#include "creature/smart_cover_storage.h"

IC smart_cover::storage* CCoverManager::smart_covers_storage() const { return m_smart_covers_storage; }
template <typename _evaluator_type, typename _restrictor_type>
IC bool CCoverManager::inertia(
    Fvector const& position, float radius, _evaluator_type& evaluator, const _restrictor_type& restrictor) const
{
    // check if evaluator has no inertion or it's time to reevaluate
    if (!evaluator.inertia(position, radius))
        return (false);

    // so, evaluator has inertion and it's not time to search
    // check if we didn't select cover last time
    if (!evaluator.selected())
        return (true);

    // so, evaluator has inertion and it's not time to search
    // so, evaluator did select cover last time
    // check if this cover is still accessible
    if (!evaluator.accessible(evaluator.selected()->position()))
        return (false);

    // so, evaluator has inertion and it's not time to search
    // so, evaluator did select cover last time
    // so, cover is still accessible
    // check if restrictor still allows this cover
    if (!restrictor(evaluator.selected()))
        return (false);

    // so, evaluator has inertion and it's not time to search
    // so, evaluator did select cover last time
    // so, cover is still accessible
    // so, restrictor still allows this cover
    // therefore inertion is played
    return (true);
}

template <typename _evaluator_type, typename _restrictor_type>
IC const CCoverPoint* CCoverManager::best_cover(const Fvector& position, float radius, _evaluator_type& evaluator,
    const _restrictor_type& restrictor, float height) const
{
    if (inertia(position, radius, evaluator, restrictor))
        return (evaluator.selected());

    const CCoverPoint* last = evaluator.selected();

    evaluator.initialize(position);

    if (last)
    {
        if (position.distance_to_sqr(last->position()) < _sqr(g_cover_search->kept_radii * radius))
        {
            if (evaluator.accessible(last->position()))
                if (restrictor(last))
                    evaluator.evaluate(last, restrictor.weight(last));
        }
    }

    covers().nearest(position, radius, [&](const CCoverTree::Cover& cover) {
        if (_sqr(radius) < position.distance_to_sqr(cover.position))
            return;

        if (_abs(position.y - cover.position.y) > height)
            return;

        if (!evaluator.accessible(cover.position))
            return;

        const CCoverPoint* point = cover.point;
        if (!restrictor(point))
            return;

        evaluator.evaluate(point, restrictor.weight(point));
    });

    evaluator.finalize();

    restrictor.finalize(evaluator.selected());

    return (evaluator.selected());
}

template <typename _evaluator_type>
IC const CCoverPoint* CCoverManager::best_cover(const Fvector& position, float radius, _evaluator_type& evaluator) const
{
    return (best_cover<_evaluator_type, CCoverManager>(position, radius, evaluator, *this));
}

IC bool CCoverManager::operator()(const CCoverPoint*) const { return (true); }
IC float CCoverManager::weight(const CCoverPoint*) const { return (1.f); }
IC void CCoverManager::finalize(const CCoverPoint*) const {}

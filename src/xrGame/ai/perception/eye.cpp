// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "eye.h"
#include "sight.h"

#include "xrEngine/xr_object.h"

#include <algorithm>

namespace Perception
{
Eye::Eye(IGameObject* owner, Watcher& watcher)
    : pure_relcase(Calls<&Eye::forget>{}), m_owner(owner), m_watcher(watcher)
{
}

Eye::~Eye()
{
    if (m_asked)
        m_asked->cancel(*this);
}

void Eye::clear()
{
    if (m_asked)
        m_asked->cancel(*this);
    m_targets.clear();
    m_met.clear();
    m_kin.clear();
    m_turn = 0;
    m_rays_next = false;
}

const Eye::Target* Eye::target(const IGameObject* object) const
{
    const auto found =
        std::find_if(m_targets.begin(), m_targets.end(), [object](const Target& target) { return target.object == object; });
    return found == m_targets.end() ? nullptr : &*found;
}

bool Eye::sees(const IGameObject* object) const
{
    const Target* found = target(object);
    return found && found->seen;
}

void Eye::seen(xr_vector<IGameObject*>& found) const
{
    found.clear();
    for (const Target& target : m_targets)
        if (target.seen)
            found.push_back(target.object);
}

float Eye::share(const IGameObject* object) const
{
    const Target* found = target(object);
    return found ? found->share : 0.f;
}

// What the last look met becomes what the rays go to: both lie in the order of the numbers.
void Eye::take_met()
{
    std::erase_if(m_targets, [this](const Target& target) {
        const auto met = std::lower_bound(m_met.begin(), m_met.end(), target.id,
            [](const IGameObject* object, u16 id) { return object->ID() < id; });
        return met == m_met.end() || *met != target.object;
    });
    const size_t known = m_targets.size();
    for (IGameObject* object : m_met)
    {
        const auto at = std::lower_bound(m_targets.begin(), m_targets.begin() + known, object->ID(),
            [](const Target& target, u16 id) { return target.id < id; });
        if (at == m_targets.begin() + known || at->object != object)
            m_targets.push_back({.object = object, .id = object->ID(), .bone = no_bone});
    }
    if (m_targets.size() != known)
        std::sort(m_targets.begin(), m_targets.end(), [](const Target& a, const Target& b) { return a.id < b.id; });
}

void Eye::forget(IGameObject* object)
{
    std::erase_if(m_targets, [object](const Target& target) { return target.object == object; });
    std::erase(m_met, object);
    std::erase(m_kin, object);
}
} // namespace Perception

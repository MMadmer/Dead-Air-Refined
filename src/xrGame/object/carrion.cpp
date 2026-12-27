// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/carrion.h"
#include "object/entity_alive.h"
#include "object/Level.h"

#include <algorithm>

CEntityAlive* Carrion::body_of(const u16 id) { return smart_cast<CEntityAlive*>(Level().Objects.net_Find(id)); }

void Carrion::add(CEntityAlive& body)
{
    if (!body.cast_actor() && !std::ranges::contains(m_bodies, body.ID()))
        m_bodies.push_back(body.ID());
}

void Carrion::remove(const CEntityAlive& body) { std::erase(m_bodies, body.ID()); }

CEntityAlive* Carrion::find(const u16 id) const
{
    return std::ranges::contains(m_bodies, id) ? body_of(id) : nullptr;
}

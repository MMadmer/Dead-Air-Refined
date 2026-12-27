// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who lies dead on the level, the player left out: what small animals gather over and mutants look in at. A body tells of
// itself as it dies, comes and goes (CEntityAlive); nobody looks for one among all who live.
#pragma once

class CEntityAlive;

class Carrion
{
    xr_vector<u16> m_bodies;

    static CEntityAlive* body_of(u16 id);

public:
    void add(CEntityAlive& body); // once, however often it is told
    void remove(const CEntityAlive& body);

    bool empty() const { return m_bodies.empty(); }
    // The one of that id if it lies here.
    CEntityAlive* find(u16 id) const;

    template <class Visitor>
    void each(Visitor&& visit) const
    {
        for (const u16 id : m_bodies)
            if (CEntityAlive* const body = body_of(id))
                visit(*body);
    }
};

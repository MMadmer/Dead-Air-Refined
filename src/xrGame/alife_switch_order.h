// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <algorithm>
#include <span>

#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"
#include "xrEngine/Feel_Touch.h"

// The objects of the player's level by the distance they go online and offline at. The registry of the level asks every
// object in turn, which takes many frames; the few the player has just come near to, or has left behind, are found here
// at once. What the objects themselves say to it - a script's veto, a squad's own rule - is not known here: an object is
// put forward once each time the distance calls for a change, and is left to its turn when it declines.
//
// The place of an object is what was seen at its last turn, for a place is written from everywhere and tells nobody;
// the player's is of this moment. All the places are read in a row: thousands take microseconds.
template <typename Object>
class CALifeSwitchOrder
{
public:
    using ID = u16;

    struct Due
    {
        float distance; // squared
        ID id;
        bool online;
    };

private:
    static constexpr u32 none = u32(-1);

    struct Place
    {
        Fvector position;
        ID id;
        bool online;
        bool asked;
        Object* object;
    };

    xr_vector<Place> m_places;
    xr_vector<u32> m_index; // of an object's place, by its id
    xr_vector<Due> m_due;
    // Of the last search.
    Fvector m_viewer{};
    float m_online{}, m_offline{-1.f}; // squared

    u32 index(ID id) const { return id < m_index.size() ? m_index[id] : none; }
    bool stands_right(const Place& place, float distance) const { return place.online ? distance <= m_offline : distance > m_online; }

public:
    void add(ID id, Object* object, const Fvector& position, bool online)
    {
        if (id >= m_index.size())
            m_index.resize(id + 1, none);
        VERIFY(m_index[id] == none);
        m_index[id] = u32(m_places.size());
        m_places.push_back({position, id, online, false, object});
    }

    void remove(ID id)
    {
        const u32 place = index(id);
        if (place == none)
            return;
        m_index[id] = none;
        if (place + 1 != m_places.size())
        {
            m_places[place] = m_places.back();
            m_index[m_places[place].id] = place;
        }
        m_places.pop_back();
    }

    Object* object(ID id) const
    {
        const u32 place = index(id);
        return place == none ? nullptr : m_places[place].object;
    }

    // What is seen of an object that is there. One that is on the right side now is put forward the next time it is not.
    void see(ID id, const Fvector& position, bool online)
    {
        Place& place = m_places[index(id)];
        place.position = position;
        place.online = online;
        if (stands_right(place, position.distance_to_sqr(m_viewer)))
            place.asked = false;
    }

    // The object has had its say about the change the distance calls for.
    void asked(ID id) { m_places[index(id)].asked = true; }

    // Those on the wrong side of the distance that have not been asked yet: first the ones to come online, the nearest
    // first, then the ones to leave, the farthest first. Holds until the next call, whatever is added or removed.
    std::span<const Due> find(const Fvector& viewer, float online_distance, float offline_distance)
    {
        m_due.clear();
        m_viewer = viewer;
        m_online = _sqr(online_distance);
        m_offline = _sqr(offline_distance);
        for (Place& place : m_places)
        {
            const float distance = place.position.distance_to_sqr(viewer);
            if (stands_right(place, distance))
            {
                if (place.asked)
                    place.asked = false;
            }
            else if (!place.asked)
                m_due.push_back({distance, place.id, place.online});
        }
        std::ranges::sort(m_due, [](const Due& a, const Due& b) {
            if (a.online != b.online)
                return b.online;
            if (a.distance != b.distance)
                return a.online ? a.distance > b.distance : a.distance < b.distance;
            return a.id < b.id;
        });
        return m_due;
    }
};

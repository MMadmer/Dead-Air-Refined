// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/xrstring.h"

#include <functional>

// All that the configs define of one kind, in the order it was read; T has an `id`. A definition keeps its address until
// the table is cleared.
template <typename T>
class Definitions
{
public:
    T& add(T definition)
    {
        m_places.emplace(definition.id, m_all.size());
        return m_all.emplace_back(std::move(definition));
    }

    void clear()
    {
        xr_release(m_all, m_places);
    }

    size_t size() const { return m_all.size(); }
    const T& operator[](size_t place) const { return m_all[place]; }
    auto begin() const { return m_all.begin(); }
    auto end() const { return m_all.end(); }

    // Null for an id that nothing defines.
    const T* find(const shared_str& id) const
    {
        const auto it = m_places.find(id);
        return it == m_places.end() ? nullptr : &m_all[it->second];
    }
    T* find(const shared_str& id) { return const_cast<T*>(std::as_const(*this).find(id)); }

    // The id that stands at a place an old save names by number; none for a place the table does not have.
    shared_str id_at(int place) const { return place >= 0 && size_t(place) < size() ? m_all[place].id : shared_str(); }

private:
    xr_deque<T> m_all;
    xr_flat_hash_map<shared_str, size_t> m_places;
};

// Where the definitions of one kind stand: the files configs\gameplay\<name>.xml and the tag of a definition in them.
struct DefinitionFiles
{
    pcstr names;     // separated by commas
    pcstr tag;
    bool needed{};   // the game does not start without one of the files
    bool unclosed{}; // an element without its end tag is no error
};

using TakeDefinition = std::function<void(const XMLDocument& xml, CONST_XML_NODE node, const shared_str& id)>;

// Hands over the elements of the tag that have an id, in the order of the files. The first of an id keeps it, the others
// are reported.
void read_definitions(const DefinitionFiles& files, const TakeDefinition& take);

// `read(definition, xml, node)` fills a definition and answers whether the game can use it.
template <typename T, typename Read>
void read_definitions(Definitions<T>& table, const DefinitionFiles& files, Read&& read)
{
    table.clear();
    read_definitions(files, [&](const XMLDocument& xml, CONST_XML_NODE node, const shared_str& id) {
        T definition;
        definition.id = id;
        if (read(definition, xml, node))
            table.add(std::move(definition));
    });
}

// The texts of the children of this tag; "" of one that is empty.
xr_vector<shared_str> read_texts(const XMLDocument& xml, CONST_XML_NODE node, pcstr tag);

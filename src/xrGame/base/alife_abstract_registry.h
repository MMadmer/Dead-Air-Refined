////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_abstract_registry.h
//	Created 	: 30.06.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife abstract registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/object_interfaces.h"
#include "Common/object_broker.h"

template <typename _index_type, typename _data_type>
class CALifeAbstractRegistry : public ISerializable
{
public:
    using OBJECT_REGISTRY = xr_map<_index_type, _data_type>;
    using iterator = typename OBJECT_REGISTRY::iterator;
    using const_iterator = typename OBJECT_REGISTRY::const_iterator;

protected:
    OBJECT_REGISTRY m_objects;

public:
    using _data = _data_type;

    IC CALifeAbstractRegistry();
    virtual ~CALifeAbstractRegistry();
    void save(IWriter& memory_stream) override;
    void load(IReader& file_stream) override;
    IC const OBJECT_REGISTRY& objects() const;
    IC void add(const _index_type& index, _data_type& data, bool no_assert = false);
    IC void remove(const _index_type& index, bool no_assert = false);
    // Removes every record `predicate(index, data)` answers true for; it may change the ones it keeps.
    template <typename Predicate>
    size_t remove_if(Predicate&& predicate)
    {
        return std::erase_if(m_objects, [&](auto& record) { return predicate(record.first, record.second); });
    }
    IC _data_type* object(const _index_type& index, bool no_assert = false);
};

#include "base/alife_abstract_registry_inline.h"

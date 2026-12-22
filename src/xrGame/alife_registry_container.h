////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_registry_container.h
//	Created 	: 01.07.2004
//  Modified 	: 01.07.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife registry container class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_registry_container_space.h"
#include "alife_registry_container_composition.h"
#include "alife_abstract_registry.h"

template <typename _type, typename _base>
struct CLinearRegistryType : public _base, public _type
{
};

class CALifeRegistryContainer : public Loki::GenLinearHierarchy<registry_type_list, CLinearRegistryType>::LinBase
{
private:
    using TYPE_LIST = registry_type_list;

public:
    struct SaveState
    {
        u32 phase{};
        bool initialized{};
        bool completed{};
    };

    template <typename T>
    IC T& operator()(const T*);
    template <typename T>
    IC const T& operator()(const T*) const;
    void load(IReader& file_stream) override;
    void save(IWriter& memory_stream) override;
    void begin_save(IWriter& memory_stream, SaveState& state);
    [[nodiscard]] bool continue_save(
        IWriter& memory_stream, SaveState& state, float budgetMilliseconds);
};

#include "alife_registry_container_inline.h"

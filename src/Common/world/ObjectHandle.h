// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A reference to a game object that knows when the object is gone: the 16 bits of its network id and the generation of
// that id's slot, raised whenever an object leaves it (xrEngine/ObjectRef.h). Never saved: saves hold ids, as they
// always did.
#pragma once

#include "xrCore/xrCore.h"

#include <functional>

struct ObjectHandle
{
    static constexpr u16 no_id = u16(-1);

    u16 id{no_id};
    u16 generation{};

    explicit operator bool() const { return id != no_id; }
    friend bool operator==(const ObjectHandle&, const ObjectHandle&) = default;
};

template <>
struct std::hash<ObjectHandle>
{
    size_t operator()(const ObjectHandle handle) const noexcept
    {
        return std::hash<u32>{}(u32(handle.generation) << 16 | handle.id);
    }
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

class CBlend;

// A motion that plays on a skeleton, as everyone holds it but for the time of one call. The skeleton ends its motions when
// their time comes, and from then on the reference is null, whatever takes the memory of the motion later.
class BlendRef
{
public:
    CBlend* get() const;
    CBlend* operator->() const { return get(); }
    CBlend& operator*() const { return *get(); }
    explicit operator bool() const { return get() != nullptr; }
    // Whether it is the same motion, be it over or not.
    bool operator==(const BlendRef&) const = default;

    // For the skeleton that plays it: a motion yet to be told what it is, and the end of it for everyone.
    static BlendRef take();
    void give_back() const;

private:
    struct Slot;
    class Store;
    static Store& store();

    Slot* m_slot{};
    u32 m_life{};
};

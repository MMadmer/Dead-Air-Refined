// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The hands of somebody who carries a weapon and fires it himself: `line_of_fire` of the holder says where he aims.
#pragma once

#include "combat/WeaponMount.h"
#include "xrEngine/Feel_Touch.h"

template <class Holder>
class CHandsMount final : public combat::IWeaponMount
{
public:
    explicit CHandsMount(Holder& holder) : m_holder(holder) {}
    CHandsMount(const CHandsMount&) = delete;
    CHandsMount& operator=(const CHandsMount&) = delete;

    combat::Line aim(const Fvector& reach = {}) override { return m_holder.line_of_fire(reach); }
    u16 shooter() const override { return m_holder.ID(); }
    bool may_fire() override { return m_holder.may_fire(); }

private:
    Holder& m_holder;
};

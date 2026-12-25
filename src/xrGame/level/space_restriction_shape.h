// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A restrictor that stands on the level.
#pragma once

#include "level/space_restriction_snapshot.h"
#include "xrEngine/xr_collide_form.h"

class CSpaceRestrictor;

class CSpaceRestrictionShape final : public IRestrictor
{
public:
    explicit CSpaceRestrictionShape(const CSpaceRestrictor& restrictor) : m_restrictor(restrictor) {}

    bool inside(const Fsphere& ball) const override;
    Fsphere bounds() const override;
    // Found out by the first who asks.
    const CRegionNodes& nodes() const override;

private:
    const CSpaceRestrictor& m_restrictor;
    mutable std::once_flag m_nodes_are_known;
    mutable CRegionNodes m_nodes;
};

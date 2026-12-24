// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A restrictor that stands on the level.
#pragma once

#include "space_restriction_snapshot.h"
#include "xrEngine/xr_collide_form.h"

class CSpaceRestrictor;

class CSpaceRestrictionShape final : public IRestrictor
{
public:
    explicit CSpaceRestrictionShape(const CSpaceRestrictor& restrictor) : m_restrictor(restrictor) {}

    bool inside(const Fsphere& ball) const override;
    Fsphere bounds() const override;
    const xr_vector<u32>& border() const override;

private:
    const CSpaceRestrictor& m_restrictor;
    mutable std::once_flag m_border_is_known;
    mutable xr_vector<u32> m_border;

    void fill_shape(const CCF_Shape::shape_def& shape) const;
};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of a level as a space of the navigation: the nodes of its graph, whole in every search.
#pragma once

#include "xrNav/Space.h"

class AISpaceBase;

class CGroundSpace final : public Nav::Space
{
    const AISpaceBase& m_ai;

public:
    explicit CGroundSpace(const AISpaceBase& ai) : m_ai(ai) {}

    bool search(const Nav::Query& query, xr_vector<u32>& way) const override;
};

////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restriction_composition.h
//	Created 	: 17.08.2004
//  Modified 	: 27.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restriction composition
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "space_restriction_base.h"
#include "space_restriction_bridge.h"
#include "space_restriction_holder.h"

extern int g_restriction_checker;

class CSpaceRestrictionComposition : public CSpaceRestrictionBase
{
public:
    using CSpaceRestrictionBase::inside;

protected:
    using CBaseRestrictionPtr = SpaceRestrictionHolder::CBaseRestrictionPtr;
    using RESTRICTIONS = xr_vector<CBaseRestrictionPtr>;

protected:
    RESTRICTIONS m_restrictions;
    shared_str m_space_restrictors;
    CSpaceRestrictionHolder* m_space_restriction_holder;
    Fsphere m_sphere;

#ifdef DEBUG
private:
    void check_restrictor_type();
#endif // DEBUG

protected:
    IC void merge(CBaseRestrictionPtr restriction);

public:
    IC CSpaceRestrictionComposition(CSpaceRestrictionHolder* space_restriction_holder, shared_str space_restrictors);
    ~CSpaceRestrictionComposition() override;
    void initialize() override;
    bool inside(const Fsphere& sphere) override;
    IC shared_str name() const override;
    IC bool shape() const override;
    IC bool default_restrictor() const override;
    Fsphere sphere() const override;
#ifdef DEBUG
    void test_correctness();
#endif
};

#include "space_restriction_composition_inline.h"

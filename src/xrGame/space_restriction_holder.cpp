////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restriction_holder.cpp
//	Created 	: 17.08.2004
//  Modified 	: 27.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restriction holder
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "space_restriction_holder.h"
#include "Common/object_broker.h"
#include "space_restrictor.h"
#include "space_restriction_bridge.h"
#include "space_restriction_shape.h"
#include "space_restriction_composition.h"
#include "restriction_space.h"
#include "xrCore/Memory/Scratch.h"

CSpaceRestrictionHolder::~CSpaceRestrictionHolder() { clear(); }
void CSpaceRestrictionHolder::clear()
{
    std::lock_guard lock(space_restriction_lock());

    delete_data(m_restrictions);
    m_default_out_restrictions = "";
    m_default_in_restrictions = "";
}

shared_str CSpaceRestrictionHolder::normalize_string(shared_str space_restrictors)
{
    if (!xr_strlen(space_restrictors))
        return ("");

    // The names between the commas, put in order.
    xr_string text = space_restrictors.c_str();
    const ScratchScope scratch;
    ScratchVector<pcstr> names(scratch);
    names.push_back(text.c_str());
    for (char& sign : text)
    {
        if (sign != ',')
            continue;
        sign = 0;
        names.push_back(&sign + 1);
    }
    if (names.size() == 1)
        return (space_restrictors);

    std::sort(names.begin(), names.end(), pred_str());

    xr_string result;
    result.reserve(text.size() + 1);
    for (const pcstr name : names)
    {
        result += name;
        result += ',';
    }
    result.pop_back();
    return (result.c_str());
}

SpaceRestrictionHolder::CBaseRestrictionPtr CSpaceRestrictionHolder::restriction(shared_str space_restrictors)
{
    std::lock_guard lock(space_restriction_lock());

    if (!xr_strlen(space_restrictors))
        return (nullptr);

    space_restrictors = normalize_string(space_restrictors);

    RESTRICTIONS::const_iterator I = m_restrictions.find(space_restrictors);
    if (I != m_restrictions.end())
        return ((*I).second);

    collect_garbage();

    CSpaceRestrictionBase* composition = xr_new<CSpaceRestrictionComposition>(this, space_restrictors);
    CSpaceRestrictionBridge* bridge = xr_new<CSpaceRestrictionBridge>(composition);
    m_restrictions.insert(std::make_pair(space_restrictors, bridge));
    return (bridge);
}

void CSpaceRestrictionHolder::register_restrictor(
    CSpaceRestrictor* space_restrictor, const RestrictionSpace::ERestrictorTypes& restrictor_type)
{
    std::lock_guard lock(space_restriction_lock());

    string4096 m_temp_string;
    shared_str space_restrictors = space_restrictor->cName();
    if (restrictor_type != RestrictionSpace::eDefaultRestrictorTypeNone)
    {
        shared_str* temp;
        if (restrictor_type == RestrictionSpace::eDefaultRestrictorTypeOut)
            temp = &m_default_out_restrictions;
        else
            temp = &m_default_in_restrictions;

        // This preserves the optimized Dead Air x86 behavior for every nonzero legacy type.
        shared_str temp1 = *temp;

        if (xr_strlen(*temp) && xr_strlen(space_restrictors))
            strconcat(sizeof(m_temp_string), m_temp_string, (*temp).c_str(), ",", space_restrictors.c_str());
        else
            strconcat(sizeof(m_temp_string), m_temp_string, (*temp).c_str(), space_restrictors.c_str());

        *temp = normalize_string(m_temp_string);

        if (xr_strcmp(*temp, temp1))
            on_default_restrictions_changed();
    }

    CSpaceRestrictionShape* shape =
        xr_new<CSpaceRestrictionShape>(space_restrictor, restrictor_type != RestrictionSpace::eDefaultRestrictorTypeNone);
    RESTRICTIONS::iterator I = m_restrictions.find(space_restrictors);
    if (I == m_restrictions.end())
    {
        CSpaceRestrictionBridge* bridge = xr_new<CSpaceRestrictionBridge>(shape);
        m_restrictions.insert(std::make_pair(space_restrictors, bridge));
        return;
    }

    (*I).second->change_implementation(shape);
}

bool try_remove_string(shared_str& search_string, const shared_str& string_to_search)
{
    bool found = false;
    string256 temp;
    string4096 temp1;
    *temp1 = 0;
    for (int i = 0, j = 0, n = _GetItemCount(search_string.c_str()); i < n; ++i, ++j)
    {
        if (xr_strcmp(string_to_search, _GetItem(search_string.c_str(), i, temp)))
        {
            if (j)
                xr_strcat(temp1, ",");
            xr_strcat(temp1, temp);
            continue;
        }

        found = true;
        --j;
    }

    if (!found)
        return (false);

    search_string = temp1;
    return (true);
}

void CSpaceRestrictionHolder::unregister_restrictor(CSpaceRestrictor* space_restrictor)
{
    std::lock_guard lock(space_restriction_lock());

    shared_str restrictor_id = space_restrictor->cName();
    RESTRICTIONS::iterator I = m_restrictions.find(restrictor_id);
    VERIFY(I != m_restrictions.end());

    CSpaceRestrictionBridge* bridge = (*I).second;
    m_restrictions.erase(I);

    if (try_remove_string(m_default_out_restrictions, restrictor_id))
        on_default_restrictions_changed();
    else
    {
        if (try_remove_string(m_default_in_restrictions, restrictor_id))
            on_default_restrictions_changed();
    }

    CSpaceRestrictionBase* composition = xr_new<CSpaceRestrictionComposition>(this, restrictor_id);
    bridge->change_implementation(composition);
    m_restrictions.insert(std::make_pair(restrictor_id, bridge));

    collect_garbage();
}

IC void CSpaceRestrictionHolder::collect_garbage()
{
    RESTRICTIONS::iterator I = m_restrictions.begin(), J;
    RESTRICTIONS::iterator E = m_restrictions.end();
    for (; I != E;)
    {
        if (!(*I).second->shape() && (*I).second->released() &&
            (Device.dwTimeGlobal >= (*I).second->m_last_time_dec + TIME_TO_REMOVE_GARBAGE))
        {
            J = I;
            ++I;
            xr_delete((*J).second);
            m_restrictions.erase(J);
        }
        else
            ++I;
    }
}

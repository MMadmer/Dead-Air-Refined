////////////////////////////////////////////////////////////////////////////
//	Module 		: restricted_object.cpp
//	Created 	: 18.08.2004
//  Modified 	: 23.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Restricted object
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "level/restricted_object.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "object/Level.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "xrAICore/Navigation/game_graph.h"
#include "creature/CustomMonster.h"
#include "alife/alife_simulator_base.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "level/space_restriction_snapshot.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

CRestrictedObject::~CRestrictedObject() {}
IC void construct_string(pstr result, u32 const result_size, const xr_vector<ALife::_OBJECT_ID>& restrictions)
{
    u32 count = xr_strlen(result) ? _GetItemCount(result) : 0;
    xr_vector<ALife::_OBJECT_ID>::const_iterator I = restrictions.begin();
    xr_vector<ALife::_OBJECT_ID>::const_iterator E = restrictions.end();
    for (; I != E; ++I)
    {
        CSE_ALifeDynamicObject* object = ai().alife().objects().object(*I);
        if (!object)
        {
            Msg("![E] CRestrictedObject::construct_string: cannot find restriction object %u", u32(*I));
            continue;
        }

        if (ai().game_graph().vertex(object->m_tGraphID)->level_id() != ai().level_graph().level_id())
            continue;

        if (count)
            xr_strcat(result, result_size, ",");
        xr_strcat(result, result_size, object->name_replace());
        ++count;
    }
}

BOOL CRestrictedObject::net_Spawn(CSE_Abstract* data)
{
    CSE_Abstract* abstract = (CSE_Abstract*)(data);
    CSE_ALifeMonsterAbstract* monster = smart_cast<CSE_ALifeMonsterAbstract*>(abstract);
    VERIFY(monster);
    m_applied = false;

    string4096 temp0;
    string4096 temp1;

    xr_strcpy(temp0, monster->m_out_space_restrictors.c_str());
    xr_strcpy(temp1, monster->m_in_space_restrictors.c_str());

    if (ai().get_alife())
    {
        construct_string(temp0, sizeof(temp0), monster->m_dynamic_out_restrictions);
        construct_string(temp1, sizeof(temp1), monster->m_dynamic_in_restrictions);
    }

    Level().space_restriction_manager().restrict(m_client, temp0, temp1);

    actual(true);

    return (TRUE);
}

void CRestrictedObject::net_Destroy() { Level().space_restriction_manager().unrestrict(m_client); }
u32 CRestrictedObject::accessible_nearest(const Fvector& position, Fvector& result) const
{
    VERIFY2(!accessible(position), make_string("[%s] [%f][%f][%f]", object().cName().c_str(), VPUSH(position)));

    if (const CRestrictionSnapshot* limits = snapshot())
        return limits->accessible_nearest(position, result);
    result = position;
    return ai().level_graph().vertex_id(position);
}

bool CRestrictedObject::accessible(const Fvector& position) const
{
    const CRestrictionSnapshot* limits = snapshot();
    return !limits || limits->accessible(Fsphere{position, EPS_L});
}

bool CRestrictedObject::accessible(u32 level_vertex_id) const
{
    VERIFY(ai().level_graph().valid_vertex_id(level_vertex_id));
    const CRestrictionSnapshot* limits = snapshot();
    return !limits || limits->accessible(level_vertex_id);
}

// A creature that is already where it may not be finds its way out over the border.
void CRestrictedObject::close_border(const bool starts_within) const
{
    VERIFY(!m_applied);
    m_applied = true;
    m_closed = starts_within ? snapshot() : nullptr;
    if (m_closed)
        ai().level_graph().access_mask().close(m_closed->border());
}

void CRestrictedObject::add_border(u32 start_vertex_id, float) const { close_border(accessible(start_vertex_id)); }
void CRestrictedObject::add_border(u32 start_vertex_id, u32) const { close_border(accessible(start_vertex_id)); }
void CRestrictedObject::add_border(const Fvector& start_position, const Fvector&) const
{
    close_border(accessible(start_position));
}

void CRestrictedObject::remove_border() const
{
    VERIFY(m_applied);
    m_applied = false;
    if (m_closed)
        ai().level_graph().access_mask().open(m_closed->border());
    m_closed = nullptr;
}

shared_str CRestrictedObject::in_restrictions() const { return m_client.in_restrictions(); }
shared_str CRestrictedObject::out_restrictions() const { return m_client.out_restrictions(); }
shared_str CRestrictedObject::base_in_restrictions() const { return m_client.base_in_restrictions(); }
shared_str CRestrictedObject::base_out_restrictions() const { return m_client.base_out_restrictions(); }

IC void CRestrictedObject::add_object_restriction(
    ALife::_OBJECT_ID id, const RestrictionSpace::ERestrictorTypes& restrictor_type)
{
    Level().Post({ GE_ADD_RESTRICTION, object().ID(), GameEvent::Restriction{ id, restrictor_type } });
}

IC void CRestrictedObject::remove_object_restriction(
    ALife::_OBJECT_ID id, const RestrictionSpace::ERestrictorTypes& restrictor_type)
{
    Level().Post({ GE_REMOVE_RESTRICTION, object().ID(), GameEvent::Restriction{ id, restrictor_type } });
}

// Whether the comma-separated list names this very item.
static bool list_holds(pcstr list, pcstr item)
{
    const std::string_view wanted{item};
    std::string_view rest{list ? list : ""};
    while (!rest.empty())
    {
        const size_t comma = rest.find(',');
        if (rest.substr(0, comma) == wanted)
            return true;
        if (comma == std::string_view::npos)
            break;
        rest.remove_prefix(comma + 1);
    }
    return false;
}

template <typename P, bool value>
IC void CRestrictedObject::construct_restriction_string(pstr temp_restrictions, u32 const temp_restrictions_size,
    const xr_vector<ALife::_OBJECT_ID>& restrictions, shared_str current_restrictions, const P& p)
{
    u32 count = 0;
    *temp_restrictions = 0;
    xr_vector<ALife::_OBJECT_ID>::const_iterator I = restrictions.begin();
    xr_vector<ALife::_OBJECT_ID>::const_iterator E = restrictions.end();
    for (; I != E; ++I)
    {
        IGameObject* object = Level().Objects.net_Find(*I);
        if (!object || list_holds(current_restrictions.c_str(), object->cName().c_str()) == value)
            continue;

        p(this, object->ID());

        if (count)
            xr_strcat(temp_restrictions, temp_restrictions_size, ",");

        xr_strcat(temp_restrictions, temp_restrictions_size, object->cName().c_str());

        count++;
    }
}

template <bool add>
struct CRestrictionPredicate
{
    RestrictionSpace::ERestrictorTypes m_restrictor_type;

    IC CRestrictionPredicate(RestrictionSpace::ERestrictorTypes restrictor_type)
    {
        m_restrictor_type = restrictor_type;
    }

    IC void operator()(CRestrictedObject* object, ALife::_OBJECT_ID id) const
    {
        if constexpr (add)
            object->add_object_restriction(id, m_restrictor_type);
        else
            object->remove_object_restriction(id, m_restrictor_type);
    }
};

void CRestrictedObject::add_restrictions(
    const xr_vector<ALife::_OBJECT_ID>& out_restrictions, const xr_vector<ALife::_OBJECT_ID>& in_restrictions)
{
    if (out_restrictions.empty() && in_restrictions.empty())
        return;

    string4096 temp_out_restrictions;
    string4096 temp_in_restrictions;

    construct_restriction_string<CRestrictionPredicate<true>, true>(temp_out_restrictions,
        sizeof(temp_out_restrictions), out_restrictions, this->out_restrictions(),
        CRestrictionPredicate<true>(RestrictionSpace::eRestrictorTypeOut));
    construct_restriction_string<CRestrictionPredicate<true>, true>(temp_in_restrictions, sizeof(temp_in_restrictions),
        in_restrictions, this->in_restrictions(), CRestrictionPredicate<true>(RestrictionSpace::eRestrictorTypeIn));

    VERIFY(!applied());
    Level().space_restriction_manager().add_restrictions(m_client, temp_out_restrictions, temp_in_restrictions);

    actual(false);
}

void CRestrictedObject::remove_restrictions(
    const xr_vector<ALife::_OBJECT_ID>& out_restrictions, const xr_vector<ALife::_OBJECT_ID>& in_restrictions)
{
    if (out_restrictions.empty() && in_restrictions.empty())
        return;

    string4096 temp_out_restrictions;
    string4096 temp_in_restrictions;

    construct_restriction_string<CRestrictionPredicate<false>, false>(temp_out_restrictions,
        sizeof(temp_out_restrictions), out_restrictions, this->out_restrictions(),
        CRestrictionPredicate<false>(RestrictionSpace::eRestrictorTypeOut));
    construct_restriction_string<CRestrictionPredicate<false>, false>(temp_in_restrictions,
        sizeof(temp_in_restrictions), in_restrictions, this->in_restrictions(),
        CRestrictionPredicate<false>(RestrictionSpace::eRestrictorTypeIn));

    VERIFY(!applied());
    Level().space_restriction_manager().remove_restrictions(m_client, temp_out_restrictions, temp_in_restrictions);

    actual(false);
}

void CRestrictedObject::add_restrictions(const shared_str& out_restrictions, const shared_str& in_restrictions)
{
    if (!out_restrictions.size() && !in_restrictions.size())
        return;

    VERIFY(!applied());
    Level().space_restriction_manager().add_restrictions(m_client, out_restrictions, in_restrictions);

    actual(false);
}

void CRestrictedObject::remove_restrictions(const shared_str& out_restrictions, const shared_str& in_restrictions)
{
    if (!out_restrictions.size() && !in_restrictions.size())
        return;

    VERIFY(!applied());
    Level().space_restriction_manager().remove_restrictions(m_client, out_restrictions, in_restrictions);

    actual(false);
}

void CRestrictedObject::remove_all_restrictions(const RestrictionSpace::ERestrictorTypes& restrictor_type)
{
    Level().Post({ GE_REMOVE_ALL_RESTRICTIONS, object().ID(), GameEvent::Restrictions{ restrictor_type } });
}

void CRestrictedObject::remove_all_restrictions()
{
    remove_all_restrictions(RestrictionSpace::eRestrictorTypeOut);
    remove_all_restrictions(RestrictionSpace::eRestrictorTypeIn);

    if (in_restrictions().size() || out_restrictions().size())
        actual(false);

    Level().space_restriction_manager().restrict(m_client, "", "");
}

void CRestrictedObject::actual(bool value)
{
    m_actual = value;
    if (!actual())
        m_object->on_restrictions_change();
}

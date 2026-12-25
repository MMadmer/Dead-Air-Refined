////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover.h
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Smart cover class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/cover_point.h"
#include "creature/smart_cover_description.h"
#include "creature/smart_cover_detail.h"

namespace smart_cover { class loophole; }
namespace smart_cover { class object; }

#ifndef SMART_COVER_H_INCLUDED
#define SMART_COVER_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "xrScriptEngine/script_space_forward.hpp"
#include "creature/smart_cover_description.h"
#include "creature/cover_point.h"
#include "creature/smart_cover_loophole.h"
#include "creature/smart_cover_object.h"

namespace smart_cover
{
class storage;

class cover final : public CCoverPoint, private Noncopyable
{
public:
    using DescriptionPtr = intrusive_ptr<smart_cover::description, detail::intrusive_base_time>;
    using Vertices = xr_vector<std::pair<loophole const*, u32>>;
    using Loopholes = description::Loopholes;

private:
    using inherited = CCoverPoint;

private:
    DescriptionPtr m_description;
    // The nodes of every loophole of the description: a way leads through the ones that are not offered too.
    Vertices m_vertices;
    Loopholes m_loopholes;
    object const& m_object;
    shared_str m_id;
    bool m_is_combat_cover;
    bool m_can_fire;

public:
    cover(object const& object, DescriptionPtr description, bool is_combat_cover, bool can_fire,
        luabind::adl::object const& loopholes);
    ~cover();
    IC Loopholes const& loopholes() const;
    IC object const& get_object() const;
    IC Fvector fov_position(loophole const& loophole) const;
    IC Fvector fov_direction(loophole const& loophole) const;
    IC Fvector danger_fov_direction(loophole const& loophole) const;
    IC Fvector enter_direction(loophole const& loophole) const;
    // u32(-1) for a loophole of another description.
    u32 level_vertex_id(loophole const& loophole) const;
    IC Fvector position(Fvector const& position) const;
    loophole* best_loophole(
        Fvector const& position, float& value, bool const& use_default_behaviour, bool is_smart_cover_entered) const;
    IC DescriptionPtr const& get_description() const;
    void evaluate_loophole(
        Fvector const& position, loophole*& source, loophole*& result, float& value, bool is_smart_cover_entered) const;
    IC shared_str const& id() const;
    void evaluate_loophole_for_default_usage(
        Fvector const& position, smart_cover::loophole*& source, smart_cover::loophole*& result, float& value) const;
    bool is_position_in_fov(loophole const& source, Fvector const& position) const;
    bool is_position_in_danger_fov(loophole const& source, Fvector const& position) const;
    bool is_position_in_range(loophole const& source, Fvector const& position) const;
    IC bool is_combat_cover() const;
    IC bool can_fire() const;
};

} // namespace smart_cover

#include "creature/smart_cover_inline.h"

#endif // SMART_COVER_H_INCLUDED

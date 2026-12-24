// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Solver/SolverBody.h"

#include "xrCore/Animation/Bone.hpp"
#include "IPhysicsGeometry.h"

#include <optional>

class CPHElement;

// One of the forms an element consists of, in the frame of its bone. It keeps its address when it goes to another
// element: a joint and a list of what was taken remember it.
class CPHElementShape final : public IPhysicsGeometry
{
public:
    CPHElementShape(const Solver::Part& part, const CPHElement& element) : m_part(part), m_element(&element) {}

    const Solver::Part& part() const { return m_part; }
    u16 bone() const { return m_part.bone; }
    void set_bone(u16 bone) { m_part.bone = bone; }
    void set_material(u16 material) { m_part.material = material; }
    void set_flags(Flags16 flags) { m_flags = flags; } // SBoneShape::EShapeFlags
    void set_element(const CPHElement& element) { m_element = &element; }
    u16 number() const; // among those of its element

    // The same form as it is seen from another frame.
    void move(const Fmatrix& frame);

    float volume() const { return Solver::volume(m_part); }
    float radius() const;
    // The form from its middle along an axis of the world: what is above and below `center` on it.
    void get_Extensions(const Fvector& axis, float center, float& low, float& high) const;

    void get_xform(Fmatrix& form) const override;
    void get_Box(Fmatrix& form, Fvector& size) const override;
    bool collide_fluids() const override { return !m_flags.test(SBoneShape::sfNoFogCollider); }

#ifdef DEBUG
    void dbg_draw(u32 color) const;
#endif

private:
    Solver::Part m_part;
    Flags16 m_flags{};
    const CPHElement* m_element;
};

// A form of a bone as `offset` places it; nothing for a bone without one.
std::optional<Solver::Part> shape_part(const SBoneShape& shape, const Fmatrix& offset);

// What is above and below `center` on an axis of the world, of everything in the list.
template <typename Members>
void join_extensions(const Members& members, const Fvector& axis, float center, float& low, float& high)
{
    low = flt_max;
    high = -flt_max;
    for (const auto& member : members)
    {
        float member_low, member_high;
        member->get_Extensions(axis, center, member_low, member_high);
        low = std::min(low, member_low);
        high = std::max(high, member_high);
    }
}

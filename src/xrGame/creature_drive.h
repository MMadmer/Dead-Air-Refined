// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the body of a creature is carried, one class for each way of moving (drives/). A creature has those its kind
// names and moves by one of them at a time. The drive says where the body is, how it is turned and what is up for it:
// who needs that asks the frame, never the world. A new way of moving is listed in creature_drive.cpp.
#pragma once

#include "Common/world/BodyFrame.h"
#include "xrNav/Leap.h"

#include <optional>
#include <span>
#include <string_view>
#include "xrEngine/Feel_Touch.h"

class CCustomMonster;
class CFlight;

class XR_NOVTABLE CreatureDrive
{
protected:
    CCustomMonster& body;

    // A frame with the place and the heading of the body.
    [[nodiscard]] BodyFrame headed(BodyFrame frame) const;

public:
    explicit CreatureDrive(CCustomMonster& body) : body(body) {}
    virtual ~CreatureDrive() = default;

    virtual void load(pcstr /*section*/) {}
    virtual void reinit() {}
    // The body is there and begins with it.
    virtual void spawned() {}
    // The body goes over to it from another one, or from it to another one.
    virtual void enter() {}
    virtual void leave() {}
    // Somebody else has put the body where it is.
    virtual void placed() {}
    // The body is dead or leaves the level: nothing carries it any more.
    virtual void gone() {}
    // At a scheduled turn of the creature.
    virtual void update() {}

    // A frame of the way: the place of the body then.
    virtual Fvector move(float dt) = 0;

    // The axes of what looks so, by the body's own up.
    [[nodiscard]] virtual Fmatrix looking(float yaw, float pitch) const;
    // A direction as it lies to the body when what bears it is taken for level ground, and back. A creature thinks in the
    // angles of the first: to turn to something is to turn to the heading of to_level().
    [[nodiscard]] virtual Fvector to_level(const Fvector& direction) const { return direction; }
    [[nodiscard]] virtual Fvector from_level(const Fvector& direction) const { return direction; }
    // Turns the body so where it is.
    void face(float yaw, float pitch);
    // Puts it at a place; turned as it is seen to look.
    void stand(const Fvector& place);
    virtual void stand(const Fvector& place, float yaw, float pitch);

    [[nodiscard]] virtual BodyFrame frame() const { return headed({}); }
    // How fast the body really goes its way; nothing where that is what it is asked for.
    [[nodiscard]] virtual std::optional<float> speed() const { return {}; }
    // The yaw the body has by the way it goes; nothing where it is turned as it is asked.
    [[nodiscard]] virtual std::optional<float> yaw() const { return {}; }
    // How far what bears the body has turned it in a frame, as a heading grows; a yaw is a heading inverted.
    [[nodiscard]] virtual float turned(float /*dt*/) const { return 0.f; }

    // It finds its way itself, through the air or over walls: the ground says where that way ends and nothing more.
    [[nodiscard]] virtual bool finds_own_way() const { return false; }
    // It has looked for one to a place over a node of the ground, and there is none.
    [[nodiscard]] virtual bool leads_nowhere(u32 /*node*/) const { return false; }
    // Where it goes along its way, a unit. False without a way.
    [[nodiscard]] virtual bool goes_to(Fvector& direction) const;
    // Of who goes through the air.
    [[nodiscard]] virtual const CFlight* flight() const { return nullptr; }

    // The least leap to a place, so many times as fast. Nothing when the body cannot leap there from where it is.
    [[nodiscard]] virtual std::optional<Nav::Leap> leap_to(const Fvector& target, float times) const;
    virtual void leap(const Nav::Leap& leap);
};

namespace CreatureDrives
{
struct Kind
{
    std::string_view name;
    xr_unique_ptr<CreatureDrive> (*make)(CCustomMonster& body);
};

std::span<const Kind> all();
const Kind* find(std::string_view name);
} // namespace CreatureDrives

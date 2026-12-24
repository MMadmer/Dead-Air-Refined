// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the body of a creature is carried, one class for each way of moving (drives/). A creature has those its kind
// names and moves by one of them at a time. The drive says where the body is, how it is turned and what is up for it:
// who needs that asks the frame, never the world. A new way of moving is listed in creature_drive.cpp.
#pragma once

#include "Common/world/BodyFrame.h"

#include <span>
#include <string_view>

class CCustomMonster;

class XR_NOVTABLE CreatureDrive
{
protected:
    CCustomMonster& body;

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

    // A frame of the way: the place of the body then.
    virtual Fvector move(float dt) = 0;

    // Puts the body at a place; turned, by its own up, as it is seen to look.
    virtual void stand(const Fvector& place);
    virtual void stand(const Fvector& place, float yaw, float pitch);
    // Turns it where it is.
    virtual void face(float yaw, float pitch);

    [[nodiscard]] virtual BodyFrame frame() const;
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

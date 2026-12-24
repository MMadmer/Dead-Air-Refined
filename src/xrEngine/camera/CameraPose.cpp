// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "CameraPose.h"

#include "xrCore/_vector3d_ext.h"

namespace
{
// `inner` is told inside the frame that `outer` turns. (The engine's quaternions multiply from the inner one to the outer.)
Fquaternion turn_inside(const Fquaternion& outer, const Fquaternion& inner)
{
    Fquaternion turn;
    turn.mul(inner, outer);
    return turn.normalize();
}

Fquaternion inverse_turn(const Fquaternion& turn) { return Fquaternion().inverse(turn); }

Fquaternion turn_of(const Fmatrix& frame)
{
    Fquaternion turn;
    turn.set(frame);
    return turn.normalize();
}

Fvector rotation_vector(const Fquaternion& turn)
{
    const float side = turn.w < 0.f ? -1.f : 1.f;
    const Fvector axis{ turn.x * side, turn.y * side, turn.z * side };
    const float sine = axis.magnitude();
    // (Twice the sine of half an angle is the angle while the angle is small.)
    return axis * (sine > 1e-4f ? 2.f * std::atan2(sine, turn.w * side) / sine : 2.f);
}

Fquaternion turn_by(const Fvector& vector)
{
    const float half = vector.magnitude() * 0.5f;
    const float scale = half > 1e-4f ? std::sin(half) / (2.f * half) : 0.5f;
    Fquaternion turn;
    turn.set(std::cos(half), vector.x * scale, vector.y * scale, vector.z * scale);
    return turn.normalize();
}

Fvector turned(const Fquaternion& turn, const Fvector& vector)
{
    Fmatrix frame;
    frame.rotation(turn);
    Fvector result;
    frame.transform_dir(result, vector);
    return result;
}
} // namespace

Fmatrix CameraPose::matrix() const
{
    Fmatrix frame;
    frame.rotation(rotation);
    frame.c = position;
    return frame;
}

Fvector CameraPose::right() const { return matrix().i; }
Fvector CameraPose::up() const { return matrix().j; }
Fvector CameraPose::forward() const { return matrix().k; }

void CameraPose::look(const Fvector& forward, const Fvector& up)
{
    Fmatrix frame;
    frame.identity();
    frame.k = forward;
    if (frame.k.square_magnitude() < EPS_S)
        return;
    frame.k.normalize();
    frame.i.crossproduct(up, frame.k);
    if (frame.i.square_magnitude() < EPS_S)
        Fvector::generate_orthonormal_basis(frame.k, frame.j, frame.i);
    frame.i.normalize();
    frame.j.crossproduct(frame.k, frame.i);
    rotation = turn_of(frame);
}

void CameraPose::place(const Fmatrix& frame)
{
    position = frame.c;
    rotation = turn_of(frame);
}

void CameraPose::turn(const Fquaternion& local) { rotation = turn_inside(rotation, local); }

void CameraPose::turn(float heading, float pitch, float bank)
{
    Fmatrix local;
    local.setHPB(heading, pitch, bank);
    turn(turn_of(local));
}

void CameraPose::step(const Fmatrix& local, float share)
{
    position.add(turned(rotation, local.c * share));
    const Fquaternion whole = turn_of(local);
    turn(share == 1.f ? whole : turn_by(rotation_vector(whole) * share));
}

void CameraPose::step(const CameraOffset& offset, float share)
{
    position.add(turned(rotation, offset.move * share));
    turn(turn_by(offset.turn * share));
}

void CameraPose::carry(const CameraPose& from, const CameraPose& to)
{
    const Fquaternion back = inverse_turn(from.rotation);
    position = to.position + turned(to.rotation, turned(back, position - from.position));
    rotation = turn_inside(to.rotation, turn_inside(back, rotation));
}

void CameraPose::approach(const CameraPose& target, float share)
{
    const Fvector way = rotation_vector(turn_inside(inverse_turn(rotation), target.rotation));
    position.add((target.position - position) * share);
    turn(turn_by(way * share));
}

CameraOffset offset_between(const CameraPose& from, const CameraPose& to)
{
    const Fquaternion back = inverse_turn(from.rotation);
    return { turned(back, to.position - from.position), rotation_vector(turn_inside(back, to.rotation)) };
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where there is room for a box a thing takes for a moment: beside what it is in, on the same side of the walls of the
// level. The thing itself is not in its own way. Sizes are full sides, places those of the middle.
#pragma once

class IPhysicsShellHolder;

void ActivateShapeExplosive(IPhysicsShellHolder& holder, const Fvector& size, Fvector& in_out_pos);
void ActivateShapePhysShellHolder(
    IPhysicsShellHolder& holder, const Fmatrix& in_xform, const Fvector& in_size, const Fvector& in_pos, Fvector& out_pos);
// False when there is not enough room; the place is where it is best then.
bool ActivateShapeCharacterPhysicsSupport(IPhysicsShellHolder& holder, const Fvector& size, const Fvector& in_pos,
    const Fmatrix& in_xform, bool not_collide_characters, bool set_rotation, Fvector& out_pos);

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrSound/SoundEvent.h"
#include "xrEngine/Feel_Touch.h"

class IGameObject;

// The sounds that go with what makes them: once a frame each is where its object, or a bone of it, is now. Whoever
// starts one tells it once and moves nothing.
//
// It goes `offset` from the object's place or from the bone's to the end of this playing. A playing that begins anew is
// told anew.
void carry_sound(const ref_sound& sound, const IGameObject& bearer, const Fvector& offset = {}, u16 bone = BI_NONE);
// All of the event that plays: after its start and after each of its moments.
void carry_sound(const SoundEvent& event, const IGameObject& bearer, const Fvector& offset = {}, u16 bone = BI_NONE);

// Where it is with such an offset.
[[nodiscard]] Fvector carried_place(const IGameObject& bearer, const Fvector& offset = {}, u16 bone = BI_NONE);

namespace carried_sounds
{
void update();
void clear();
} // namespace carried_sounds

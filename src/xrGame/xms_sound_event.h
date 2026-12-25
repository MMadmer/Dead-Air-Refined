// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrSound/SoundEvent.h"
#include "xrEngine/Feel_Touch.h"

class CScriptGameObject;
struct lua_State;

// A sound event a script gives to an object of the level: a generator, a pump, a gate. It goes with the object, and the
// script tells it the object's numbers and moments. It lasts as long as the script holds it.
// Contract: docs/dead-air/MODDING.md, "A sound event".
class XmsSoundEvent
{
    SoundEvent m_event;
    u16 m_bearer{ u16(-1) }; // by its id
    u16 m_bone{ BI_NONE };
    Fvector m_offset{ 0.f, 0.f, 0.f };

    [[nodiscard]] IGameObject* bearer() const;

public:
    XmsSoundEvent(pcstr name, CScriptGameObject* object);

    // Where on the object it is: metres from its place or, with a bone, from that.
    void hang(const Fvector& offset, pcstr bone);
    void set(pcstr number, float value);
    void set_volume(float volume);
    void set_size(float radius);
    // False when the object is not on the level or nothing of the event can be heard.
    bool start();
    void stop();
    [[nodiscard]] bool playing() const;
    // Seconds the sound of the moment lasts, 0 when there is none.
    float moment(pcstr name);

    // Whether there is an event or a sound of that name.
    [[nodiscard]] static bool exists(pcstr name);
    static void script_register(lua_State* luaState);
};

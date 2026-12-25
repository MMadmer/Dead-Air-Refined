// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "level/xms_sound_event.h"

#include "object/carried_sounds.h"
#include "object/Level.h"
#include "object/script_game_object.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/XMS/xms_assets.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

XmsSoundEvent::XmsSoundEvent(pcstr name, CScriptGameObject* object) : m_bearer(object ? object->ID() : u16(-1))
{
    m_event.create(name);
}

IGameObject* XmsSoundEvent::bearer() const
{
    return g_pGameLevel && m_bearer != u16(-1) ? Level().Objects.net_Find(m_bearer) : nullptr;
}

void XmsSoundEvent::hang(const Fvector& offset, pcstr bone)
{
    m_offset = offset;
    m_bone = BI_NONE;
    const IGameObject* object = bearer();
    IKinematics* model = object && bone && *bone ? smart_cast<IKinematics*>(object->Visual()) : nullptr;
    if (!model)
        return;
    m_bone = model->LL_BoneID(bone);
    if (m_bone == BI_NONE)
        Msg("! a sound event of '%s' goes with its bone '%s', which it lacks", object->cName().c_str(), bone);
}

void XmsSoundEvent::set(pcstr number, float value) { m_event.set(m_event.number(number), value); }

void XmsSoundEvent::set_volume(float volume) { m_event.set_volume(volume); }

void XmsSoundEvent::set_size(float radius) { m_event.set_size(radius); }

bool XmsSoundEvent::start()
{
    IGameObject* object = bearer();
    if (!object)
        return false;
    m_event.start(object, carried_place(*object, m_offset, m_bone));
    carry_sound(m_event, *object, m_offset, m_bone);
    return m_event.playing();
}

void XmsSoundEvent::stop() { m_event.stop(true); }

bool XmsSoundEvent::playing() const { return m_event.playing(); }

float XmsSoundEvent::moment(pcstr name)
{
    IGameObject* object = bearer();
    if (!object)
        return 0.f;
    const float seconds = m_event.play(m_event.moment(name), object, carried_place(*object, m_offset, m_bone));
    carry_sound(m_event, *object, m_offset, m_bone);
    return seconds;
}

bool XmsSoundEvent::exists(pcstr name)
{
    return name && *name && (XMS::Assets::FindSoundEvent(name) || GEnv.Sound->exists(name));
}

void XmsSoundEvent::script_register(lua_State* luaState)
{
    using namespace luabind;
    module(luaState)
    [
        def("xms_native_sound_event_exists", &XmsSoundEvent::exists),
        class_<XmsSoundEvent>("xms_sound_event")
            .def(constructor<pcstr, CScriptGameObject*>())
            .def("hang", &XmsSoundEvent::hang)
            .def("set", &XmsSoundEvent::set)
            .def("set_volume", &XmsSoundEvent::set_volume)
            .def("set_size", &XmsSoundEvent::set_size)
            .def("start", &XmsSoundEvent::start)
            .def("stop", &XmsSoundEvent::stop)
            .def("playing", &XmsSoundEvent::playing)
            .def("moment", &XmsSoundEvent::moment)
    ];
}

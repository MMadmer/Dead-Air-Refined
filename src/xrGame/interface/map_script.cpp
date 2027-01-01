// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"
#include "interface/map_script.h"

#include "object/Level.h"
#include "level/map_manager.h"

namespace
{
CMapLocation* FindScripted(const CScriptMapLocation* self) { return Level().MapManager().Find(self->Id()); }

// A method of the class that asks the location, with what it answers when there is none.
template <auto Method, auto Absent>
auto Asked(const CScriptMapLocation* self) -> decltype(Absent)
{
    CMapLocation* location = FindScripted(self);
    return location ? (location->*Method)() : Absent;
}

template <auto Method>
void Told(const CScriptMapLocation* self)
{
    if (CMapLocation* location = FindScripted(self))
        (location->*Method)();
}

template <auto Method>
void SwitchedPointer(const CScriptMapLocation* self)
{
    Told<Method>(self);
    Level().MapManager().OnPointersSwitched();
}

Fvector LocationPosition(const CScriptMapLocation* self)
{
    const CMapLocation* location = FindScripted(self);
    return location ? location->GetPosition() : Fvector().set(0.f, 0.f, 0.f);
}
} // namespace

void CScriptMapManager::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptMapManager>("CMapManager")
            .def(constructor<>())
            .def("RemoveMapLocationByObjectID", +[](CScriptMapManager*, u16 id)
            {
                Level().MapManager().RemoveMapLocationByObjectID(id);
            })
            .def("RemoveMapLocation", +[](CScriptMapManager*, const CScriptMapLocation* location)
            {
                if (location)
                    Level().MapManager().RemoveMapLocation(location->Id());
            })
            .def("DisableAllPointers", +[](CScriptMapManager*) { Level().MapManager().DisableAllPointers(); })
    ];
}

void CScriptMapLocation::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptMapLocation>("CMapLocation")
            .def("HintEnabled", &Asked<&CMapLocation::HintEnabled, false>)
            .def("GetHint", +[](const CScriptMapLocation* self) -> pcstr
            {
                const CMapLocation* location = FindScripted(self);
                return location ? location->GetHint() : nullptr;
            })
            .def("SetHint", +[](const CScriptMapLocation* self, pcstr hint)
            {
                if (CMapLocation* location = FindScripted(self))
                    location->SetHint(hint);
            })
            .def("PointerEnabled", +[](const CScriptMapLocation* self)
            {
                const CMapLocation* location = FindScripted(self);
                return location && Level().MapManager().Shows(*location) && location->PointerEnabled();
            })
            .def("EnablePointer", &SwitchedPointer<&CMapLocation::EnablePointer>)
            .def("DisablePointer", &SwitchedPointer<&CMapLocation::DisablePointer>)
            .def("SpotSize", +[](const CScriptMapLocation* self)
            {
                const CMapLocation* location = FindScripted(self);
                return location ? Level().MapManager().Styles()[location->Style()].size : Fvector2{};
            })
            .def("IsUserDefined", &Asked<&CMapLocation::IsUserDefined, false>)
            .def("SetUserDefinedFlag", +[](const CScriptMapLocation* self, BOOL state)
            {
                if (CMapLocation* location = FindScripted(self))
                    location->SetUserDefinedFlag(!!state);
            })
            .def("HighlightSpot", +[](const CScriptMapLocation* self, bool state, const Fcolor& color)
            {
                if (CMapLocation* location = FindScripted(self))
                    location->SetSpotColor(
                        state ? color_rgba((u32)color.r, (u32)color.g, (u32)color.b, (u32)color.a) : 0xffffffff);
            })
            .def("Collidable", &Asked<&CMapLocation::Collidable, false>)
            .def("SpotEnabled", +[](const CScriptMapLocation* self)
            {
                const CMapLocation* location = FindScripted(self);
                return location && Level().MapManager().Shows(*location);
            })
            .def("EnableSpot", &Told<&CMapLocation::EnableSpot>)
            .def("DisableSpot", &Told<&CMapLocation::DisableSpot>)
            .def("GetLevelName", +[](const CScriptMapLocation* self) -> pcstr
            {
                CMapLocation* location = FindScripted(self);
                return location ? location->GetLevelName().c_str() : nullptr;
            })
            .def("GetPosition", +[](const CScriptMapLocation* self)
            {
                const Fvector position = LocationPosition(self);
                return Fvector2{position.x, position.z};
            })
            .def("ObjectID", &Asked<&CMapLocation::ObjectID, CMapLocation::NoObject>)
            .def("GetLastPosition", &LocationPosition)
    ];
}

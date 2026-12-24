#pragma once

#include "Frame/FrameSchedule.h"
#include "xrCore/clsid.h"

class IGame_Persistent;

class XR_NOVTABLE IFactoryObject
{
public:
    virtual ~IFactoryObject() = 0;
    virtual CLASS_ID& GetClassId() = 0;
    virtual IFactoryObject* _construct() = 0;
};

inline IFactoryObject::~IFactoryObject() = default;
inline IFactoryObject* IFactoryObject::_construct() { return this; }

// What the factory makes, over the interface it shows (SpatialOf).
template <std::derived_from<IFactoryObject> Interface>
class XR_NOVTABLE FactoryObjectOf : public Interface
{
public:
    CLASS_ID CLS_ID{};

    CLASS_ID& GetClassId() override { return CLS_ID; }
    IFactoryObject* _construct() override { return IFactoryObject::_construct(); }
};

using FactoryObjectBase = FactoryObjectOf<IFactoryObject>;

// What the game gives the engine (xrGame/xrGame.cpp).
namespace xrGame
{
void Initialize();
void Finalize();
// The game's part of the frame.
[[nodiscard]] xray::frame::Table FrameTable();
IGame_Persistent* CreatePersistent();
// An object of the class, or nullptr when the game has no such class.
IFactoryObject* CreateObject(CLASS_ID clsid);
} // namespace xrGame

bool is_enough_address_space_available();

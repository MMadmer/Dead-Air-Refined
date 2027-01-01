#pragma once

#include "Frame/FrameSchedule.h"
#include "xrCore/clsid.h"
#include "xrCore/xrstring.h"

#include <memory>

class CObjectSpace;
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

// What the game gives the engine (xrGame/run/xrGame.cpp).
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

namespace effects
{
struct World;
}

// The weather, the air, the water and the snow of the world as the engine steps them. Whatever else they are to anybody is
// said by the weather's own headers (Environment.h).
class XR_NOVTABLE IEnvironment
{
public:
    virtual ~IEnvironment() = default;

    virtual void load() = 0;
    virtual void unload() = 0;
    // What a level has of its own: its weather and the materials of its water.
    virtual void LoadLevel(const shared_str& level) = 0;
    // The world is gone, a level's or the menu's: so are its water, its snow and its openness, for everybody.
    virtual void ForgetWorld() = 0;
    virtual void OnFrame() = 0;
    // The sky goes by this cycle at once, laid over the weather's own, which comes back with an empty name.
    virtual void LayCycle(const shared_str& cycle) = 0;
    // What effects ask of the world, and the wind at a point.
    virtual const effects::World& EffectsWorld() const = 0;
    virtual Fvector BreezeAt(const Fvector& point) const = 0;
    // The weather's wind for those who work out the gusts of many points themselves (engine.open_wind, engine.gusts).
    struct OpenWind
    {
        Fvector wind, gusts;
    };
    virtual OpenWind TellOpenWind() const = 0;
    // The way the light of the sky's lamp goes, zero while it gives none.
    virtual Fvector SunlightWay() const = 0;
};

// The ground of a level that is made of voxels, likewise (VoxelTerrain.h).
class XR_NOVTABLE IVoxelTerrain
{
public:
    virtual ~IVoxelTerrain() = default;

    // The level's own file, if it has one, with what the modules lay over it, beside `space`'s static model. Within the
    // level's loading, on any thread.
    virtual void Load(pcstr level, CObjectSpace& space) = 0;
    virtual void OnFrame() = 0;
};

// What the weather, which stands above the engine's kernel, gives it (env/WeatherAPI.cpp).
namespace xray::weather
{
// The weather's part of the frame.
[[nodiscard]] frame::Table FrameTable();
void RegisterConsole();
[[nodiscard]] std::unique_ptr<IEnvironment> CreateEnvironment();
[[nodiscard]] std::unique_ptr<IVoxelTerrain> CreateVoxelTerrain();
// How far the weather lets the eye see, metres.
[[nodiscard]] float FarPlane();
} // namespace xray::weather

bool is_enough_address_space_available();

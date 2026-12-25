#pragma once

#include "Common/Noncopyable.hpp"

#include "xrCore/xr_types.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_sphere.h"

#include "SpatialIndex.h"
#include "xrCDB.h"

//////////////////////////////////////////////////////////////////////////
// definition (Portal)
class IRender_Portal
{
public:
    virtual ~IRender_Portal() = default;
};

//////////////////////////////////////////////////////////////////////////
// definition (Sector)
class IRender_Sector
{
public:
    using sector_id_t = size_t;
    static auto constexpr INVALID_SECTOR_ID = static_cast<sector_id_t>(-1);

    virtual ~IRender_Sector() = default;
    sector_id_t unique_id{INVALID_SECTOR_ID};
};

//////////////////////////////////////////////////////////////////////////
enum
{
    STYPE_RENDERABLE = (1 << 0),
    STYPE_LIGHTSOURCE = (1 << 1),
    STYPE_COLLIDEABLE = (1 << 2),
    STYPE_VISIBLEFORAI = (1 << 3),
    STYPE_REACTTOSOUND = (1 << 4),
    STYPE_OBSTACLE = (1 << 6),
    STYPE_SHAPE = (1 << 7),
    STYPE_LIGHTSOURCEHEMI = (1 << 8)
};
//////////////////////////////////////////////////////////////////////////
// Comment:
//		ordinal objects			- renderable?, collideable?, visibleforAI?
//		physical-decorations	- renderable, collideable
//		lights					- lightsource
//		particles(temp-objects)	- renderable
//		glow					- renderable
//		sound					- ???
//////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////
class ICollisionForm;
class IGameObject;
namespace Feel
{
class Sound;
}
class IRenderable;
class IRender_Light;

// The STYPE_ bits a thing is found by. The index of a registered thing hears of every change at once.
class SpatialType : private Noncopyable
{
    friend class SpatialData;

    u32 bits{};
    SpatialIndex::Item item{ SpatialIndex::None };
    SpatialIndex& space;

    explicit SpatialType(SpatialIndex& index) : space(index) {}

public:
    operator u32() const { return bits; }
    SpatialType& operator=(u32 value)
    {
        if (bits != value)
        {
            bits = value;
            if (item != SpatialIndex::None)
                space.retype(item, bits);
        }
        return *this;
    }
    SpatialType& operator|=(u32 value) { return *this = bits | value; }
    SpatialType& operator&=(u32 value) { return *this = bits & value; }
    SpatialType& operator^=(u32 value) { return *this = bits ^ value; }
};

// The sectors a thing reaches into. One that reaches into more than the set holds counts as in all of them.
class SectorSet
{
    static constexpr u32 Capacity = 7;
    u16 ids[Capacity]{};
    u8 count{};
    bool all{};

public:
    void add(IRender_Sector::sector_id_t id)
    {
        if (id == IRender_Sector::INVALID_SECTOR_ID || holds(id))
            return;
        if (count == Capacity)
            all = true;
        else
            ids[count++] = u16(id);
    }
    bool holds(IRender_Sector::sector_id_t id) const { return all || std::find(begin(), end(), id) != end(); }
    bool everywhere() const { return all; }
    u32 size() const { return count; }
    u16 operator[](u32 i) const { return ids[i]; }
    const u16* begin() const { return ids; }
    const u16* end() const { return ids + count; }
};

// Where a thing stands among the level's sectors. The renderer finds it (R_dsgraph_structure::refresh_sectors).
struct SectorPlace
{
    SectorSet sectors; // of a renderable: all its sphere reaches into
    IRender_Sector::sector_id_t under{ IRender_Sector::INVALID_SECTOR_ID }; // the one its point stands over, by a ray
    IRender_Sector::sector_id_t entered{ IRender_Sector::INVALID_SECTOR_ID }; // the one it came into through the portals
    Fvector point{}; // where the two were found
    bool outdated{}; // moved since

    bool known() const { return under != IRender_Sector::INVALID_SECTOR_ID; }
};

class SpatialData
{
    void take();

public:
    SpatialType type;
    Fsphere sphere{}; // the index reads it when the thing is registered and when it is moved
    SectorPlace place;

    explicit SpatialData(SpatialIndex& space) : type(space) {}

    [[nodiscard]] bool registered() const { return type.item != SpatialIndex::None; }
    void enter(ISpatial& owner);
    void leave();
    void follow();
};

class XR_NOVTABLE ISpatial
{
public:
    virtual ~ISpatial() = 0;
    virtual SpatialData& GetSpatialData() = 0;
    virtual void spatial_register() = 0;
    virtual void spatial_unregister() = 0;
    virtual void spatial_move() = 0;
    virtual Fvector spatial_sector_point() = 0;
    // What a ray meets of the thing: none for one without a shape and for one that is about to be destroyed.
    virtual ICollisionForm* spatial_collision() = 0;
    virtual IGameObject* dcast_GameObject() = 0;
    virtual Feel::Sound* dcast_FeelSound() = 0;
    virtual IRenderable* dcast_Renderable() = 0;
    virtual IRender_Light* dcast_Light() = 0;
};

inline ISpatial::~ISpatial() = default;

// What gives a thing its place in the index, over the interface it shows: ISpatial itself, or one that is an ISpatial and
// more. So an object of many sides is one line of classes and has each side once.
template <std::derived_from<ISpatial> Interface>
class XR_NOVTABLE SpatialOf : public Interface
{
public:
    SpatialData spatial;

    explicit SpatialOf(SpatialIndex& space) : spatial(space) {}
    ~SpatialOf() override { spatial.leave(); }

    SpatialData& GetSpatialData() final { return spatial; }
    bool spatial_registered() const { return spatial.registered(); }
    void spatial_register() override { spatial.enter(*this); }
    void spatial_unregister() override { spatial.leave(); }
    void spatial_move() override { spatial.follow(); }
    Fvector spatial_sector_point() override { return spatial.sphere.P; }
    ICollisionForm* spatial_collision() override { return nullptr; }

    IGameObject* dcast_GameObject() override { return nullptr; }
    Feel::Sound* dcast_FeelSound() override { return nullptr; }
    IRenderable* dcast_Renderable() override { return nullptr; }
    IRender_Light* dcast_Light() override { return nullptr; }
};

using SpatialBase = SpatialOf<ISpatial>;

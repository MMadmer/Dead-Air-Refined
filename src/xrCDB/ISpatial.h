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
    STYPE_PHYSIC = (1 << 5),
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
class IGameObject;
namespace Feel
{
class Sound;
}
class IRenderable;
class IRender_Light;
class CPHObject;

// The STYPE_ bits a thing is found by. The index of a registered thing hears of every change at once.
class SpatialType : private Noncopyable
{
    friend class SpatialBase;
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
public:
    SpatialType type;
    Fsphere sphere{}; // the index reads it when the thing is registered and when it is moved
    SectorPlace place;

    explicit SpatialData(SpatialIndex& space) : type(space) {}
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
    virtual IGameObject* dcast_GameObject() = 0;
    virtual Feel::Sound* dcast_FeelSound() = 0;
    virtual IRenderable* dcast_Renderable() = 0;
    virtual IRender_Light* dcast_Light() = 0;
    virtual CPHObject* dcast_PHObject() = 0;
};

inline ISpatial::~ISpatial() = default;

class XR_NOVTABLE SpatialBase : public virtual ISpatial
{
public:
    SpatialData spatial;

    SpatialData& GetSpatialData() final { return spatial; }
    bool spatial_registered() const { return spatial.type.item != SpatialIndex::None; }
    void spatial_register() override;
    void spatial_unregister() override;
    void spatial_move() override;
    Fvector spatial_sector_point() override { return spatial.sphere.P; }

    IGameObject* dcast_GameObject() override { return nullptr; }
    Feel::Sound* dcast_FeelSound() override { return nullptr; }
    IRenderable* dcast_Renderable() override { return nullptr; }
    IRender_Light* dcast_Light() override { return nullptr; }
    CPHObject* dcast_PHObject() override { return nullptr; }
    explicit SpatialBase(SpatialIndex& space) : spatial(space) {}
    ~SpatialBase() override;

private:
    void spatial_take();
};

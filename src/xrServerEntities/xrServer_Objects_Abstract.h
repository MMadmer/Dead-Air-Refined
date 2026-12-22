////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_Abstract.h
//  Created     : 19.09.2002
//  Modified    : 18.06.2004
//  Author      : Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//  Description : Server objects
////////////////////////////////////////////////////////////////////////////

#ifndef xrServer_Objects_AbstractH
#define xrServer_Objects_AbstractH

#include "xrServer_Space.h"
#include "xrCDB/xrCDB.h"
#include "ShapeData.h"
#include "gametype_chooser.h"

class NET_Packet;

#pragma warning(push)
#pragma warning(disable : 4005)

#pragma pack(push, 4)

class XR_NOVTABLE IServerEntityShape
{
public:
    virtual ~IServerEntityShape() = 0;
    virtual void assign_shapes(CShapeData::shape_def* shapes, u32 cnt) = 0;
};

inline IServerEntityShape::~IServerEntityShape() = default;

class CSE_Visual
{
public:
    shared_str visual_name;
    shared_str startup_animation;
    enum
    {
        flObstacle = (1 << 0)
    };
    Flags8 flags;

public:
    CSE_Visual(LPCSTR name = nullptr);
    virtual ~CSE_Visual();

    void visual_read(NET_Packet& P, u16 version);
    void visual_write(NET_Packet& P);

    void set_visual(LPCSTR name, bool load = true);
    LPCSTR get_visual() const { return visual_name.c_str(); }

    virtual CSE_Visual* visual() = 0;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CSE_Motion
{
public:
    shared_str motion_name;

public:
    CSE_Motion(LPCSTR name = nullptr);
    virtual ~CSE_Motion();

    void motion_read(NET_Packet& P);
    void motion_write(NET_Packet& P);

    void set_motion(LPCSTR name);
    LPCSTR get_motion() const { return motion_name.c_str(); }

    virtual CSE_Motion* motion() = 0;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class XR_NOVTABLE IServerEntity
{
public:
    virtual ~IServerEntity() = 0;
    virtual void Spawn_Write(NET_Packet& tNetPacket, BOOL bLocal) = 0;
    virtual BOOL Spawn_Read(NET_Packet& tNetPacket) = 0;

    virtual LPCSTR name() const = 0;
    virtual void set_name(LPCSTR) = 0;
    virtual LPCSTR name_replace() const = 0;
    virtual void set_name_replace(LPCSTR) = 0;
    virtual Fvector& position() = 0;
    virtual Fvector& angle() = 0;
    virtual Flags16& flags() = 0;
    virtual IServerEntityShape* shape() = 0;
    virtual CSE_Visual* visual() = 0;
    virtual CSE_Motion* motion() = 0;
    virtual bool validate() = 0;
};

inline IServerEntity::~IServerEntity() = default;
#pragma warning(pop)

#pragma pack(pop)
#endif // xrServer_Objects_AbstractH

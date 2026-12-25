////////////////////////////////////////////////////////////////////////////
//	Module 		: attachable_item.h
//	Created 	: 11.02.2004
//  Modified 	: 11.02.2004
//	Author		: Dmitriy Iassenev
//	Description : Attachable item
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "xrCore/xr_types.h"
#include "xrCore/_matrix.h"
#include "xrCore/xrstring.h"

class CPhysicsShellHolder;
class CInventoryItem;
class IFactoryObject;

class CAttachableItem
{
private:
    CInventoryItem* m_item;
    shared_str m_bone_name;
    Fmatrix m_offset;
    u16 m_bone_id;
    bool m_enabled;

public:
    IC CAttachableItem();
    virtual ~CAttachableItem();
    virtual IFactoryObject* _construct();
    virtual CAttachableItem* cast_attachable_item() { return this; }
    virtual void reload(LPCSTR section);
    virtual void OnH_A_Chield();
    virtual void OnH_A_Independent();
    virtual bool can_be_attached() const;
    bool load_attach_position(LPCSTR section);
    virtual void afterAttach();
    virtual void afterDetach();
    IC CInventoryItem& item() const;
    CPhysicsShellHolder& object() const;
    IC shared_str bone_name() const;
    IC u16 bone_id() const;
    IC void set_bone_id(u16 bone_id);
    IC const Fmatrix& offset() const;
    IC bool enabled() const;
    virtual void enable(bool value);

protected:
    virtual bool use_parent_ai_locations() const = 0;
public:
};

#include "item/attachable_item_inline.h"

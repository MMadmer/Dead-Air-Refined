////////////////////////////////////////////////////////////////////////////
//	Module 		: attachment_owner.cpp
//	Created 	: 12.02.2004
//  Modified 	: 12.02.2004
//	Author		: Dmitriy Iassenev
//	Description : Attachment owner
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/attachment_owner.h"
#include "item/attachable_item.h"
#include "Include/xrRender/Kinematics.h"
#include "item/inventory_item.h"
#include "object/PhysicsShellHolder.h"
#include "object/GameObject.h"

CAttachmentOwner::~CAttachmentOwner() {}
void CAttachmentOwner::reload(LPCSTR section)
{
    if (!pSettings->line_exist(section, "attachable_items"))
    {
        m_attach_item_sections.clear();
        return;
    }

    LPCSTR attached_sections = pSettings->r_string(section, "attachable_items");
    u32 item_count = _GetItemCount(attached_sections);
    string256 current_item_section;
    m_attach_item_sections.resize(item_count);
    for (u32 i = 0; i < item_count; ++i)
        m_attach_item_sections[i] = _GetItem(attached_sections, i, current_item_section);
}

void CAttachmentOwner::reinit() { VERIFY(m_attached_objects.empty()); }
void CAttachmentOwner::net_Destroy()
{
#ifdef DEBUG
    if (!attached_objects().empty())
    {
        Msg("Object %s has attached items :", smart_cast<CGameObject*>(this)->cName().c_str());
    }
#endif
    R_ASSERT(attached_objects().empty());
}

void CAttachmentOwner::renderable_Parts(SceneParts& parts)
{
    if (m_attached_objects.empty())
        return;

    // They hang on the bones, whose calculation places them (AttachmentCallback).
    IRenderVisual* body = cast_game_object()->Visual();
    if (IKinematics* bones = body ? body->dcast_PKinematics() : nullptr)
        bones->CalculateBones();
    for (const CAttachableItem* attached : m_attached_objects)
    {
        CPhysicsShellHolder& object = attached->item().object();
        // the one in his hands may be attached too
        if (!parts.shows(object.Visual()))
            object.renderable_Parts(parts);
    }
}

void AttachmentCallback(IKinematics* tpKinematics)
{
    CGameObject* game_object =
        smart_cast<CGameObject*>(static_cast<IGameObject*>(tpKinematics->GetUpdateCallbackParam()));
    VERIFY(game_object);

    CAttachmentOwner* attachment_owner = smart_cast<CAttachmentOwner*>(game_object);
    VERIFY(attachment_owner);

    IKinematics* kinematics = smart_cast<IKinematics*>(game_object->Visual());
    if (!kinematics)
        return;

    xr_vector<CAttachableItem*>::const_iterator I = attachment_owner->attached_objects().begin();
    xr_vector<CAttachableItem*>::const_iterator E = attachment_owner->attached_objects().end();
    for (; I != E; ++I)
    {
        // The bone comes from the item config by name and may be absent on this owner's
        // visual: LL_BoneID yields BI_NONE, and LL_GetBoneInstance only VERIFYes the index,
        // which vanishes in release and reads far past the bone array.
        const u16 bone_id = (*I)->bone_id();
        if (bone_id == BI_NONE || bone_id >= kinematics->LL_BoneCount())
            continue;

        (*I)->item().object().XFORM().mul_43(
            kinematics->LL_GetBoneInstance(bone_id).mTransform, (*I)->offset());
        (*I)->item().object().XFORM().mulA_43(game_object->XFORM());
    }
}

void CAttachmentOwner::attach(CInventoryItem* inventory_item)
{
    xr_vector<CAttachableItem*>::const_iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::const_iterator E = m_attached_objects.end();
    for (; I != E; ++I)
    {
        if ((*I)->item().object().ID() == inventory_item->object().ID())
            return; // already attached, fake, I'll repair It
    }

    if (can_attach(inventory_item))
    {
        CAttachableItem* attachable_item = smart_cast<CAttachableItem*>(inventory_item);
        VERIFY(attachable_item);
        CGameObject* game_object = smart_cast<CGameObject*>(this);
        VERIFY(game_object && game_object->Visual());

        // Light schemes attach and detach stalker torches continuously, and the owner can
        // be caught without a skeletal visual (spawn, level unload, body teardown). The
        // VERIFY above vanishes in release, and the virtual call below would go through a
        // null smart_cast result. Skipping the attach is safe: the scheme retries later.
        IKinematics* owner_kinematics = game_object ? smart_cast<IKinematics*>(game_object->Visual()) : nullptr;
        if (!owner_kinematics)
            return;

        if (m_attached_objects.empty())
            game_object->add_visual_callback(AttachmentCallback);
        attachable_item->set_bone_id(owner_kinematics->LL_BoneID(attachable_item->bone_name()));
        m_attached_objects.push_back(smart_cast<CAttachableItem*>(inventory_item));

        inventory_item->object().setVisible(true);
        attachable_item->afterAttach();
    }
}

void CAttachmentOwner::detach(CInventoryItem* inventory_item)
{
    xr_vector<CAttachableItem*>::iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::iterator E = m_attached_objects.end();
    for (; I != E; ++I)
    {
        if ((*I)->item().object().ID() == inventory_item->object().ID())
        {
            CAttachableItem* ai = *I;
            m_attached_objects.erase(I);
            ai->afterDetach();
            if (m_attached_objects.empty())
            {
                CGameObject* game_object = smart_cast<CGameObject*>(this);
                VERIFY(game_object && game_object->Visual());
                game_object->remove_visual_callback(AttachmentCallback);

                inventory_item->object().setVisible(false);
            }
            break;
        }
    }
}

bool CAttachmentOwner::attached(const CInventoryItem* inventory_item) const
{
    return (attachedItem(inventory_item->object().ID()) != nullptr);
}

bool CAttachmentOwner::attached(shared_str sect_name) const { return (attachedItem(sect_name) != nullptr); }
bool CAttachmentOwner::can_attach(const CInventoryItem* inventory_item) const
{
    const CAttachableItem* item = smart_cast<const CAttachableItem*>(inventory_item);
    if (!item || !item->enabled() || !item->can_be_attached())
        return (false);

    //можно ли присоединять объекты такого типа
    if (m_attach_item_sections.end() ==
        std::find(m_attach_item_sections.begin(), m_attach_item_sections.end(), inventory_item->object().cNameSect()))
        return false;

    //если уже есть присоединненый объет такого типа
    if (attached(inventory_item->object().cNameSect()))
        return false;

    return true;
}

void CAttachmentOwner::reattach_items()
{
    CGameObject* game_object = smart_cast<CGameObject*>(this);
    VERIFY(game_object && game_object->Visual());

    // Visual change is exactly the moment the owner may have no skeletal visual; the
    // VERIFY vanishes in release and the call below would go through a null pointer.
    IKinematics* kinematics = game_object ? smart_cast<IKinematics*>(game_object->Visual()) : nullptr;
    if (!kinematics)
        return;

    xr_vector<CAttachableItem*>::const_iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::const_iterator E = m_attached_objects.end();
    for (; I != E; ++I)
    {
        CAttachableItem* attachable_item = *I;
        VERIFY(attachable_item);
        attachable_item->set_bone_id(kinematics->LL_BoneID(attachable_item->bone_name()));
    }
}

CAttachableItem* CAttachmentOwner::attachedItem(CLASS_ID clsid) const
{
    xr_vector<CAttachableItem*>::const_iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::const_iterator E = m_attached_objects.end();
    for (; I != E; ++I)
        if ((*I)->item().object().CLS_ID == clsid)
            return (*I);

    return nullptr;
}

CAttachableItem* CAttachmentOwner::attachedItem(u16 id) const
{
    xr_vector<CAttachableItem*>::const_iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::const_iterator E = m_attached_objects.end();
    for (; I != E; ++I)
        if ((*I)->item().object().ID() == id)
            return (*I);

    return nullptr;
}

CAttachableItem* CAttachmentOwner::attachedItem(shared_str& section) const
{
    xr_vector<CAttachableItem*>::const_iterator I = m_attached_objects.begin();
    xr_vector<CAttachableItem*>::const_iterator E = m_attached_objects.end();
    for (; I != E; ++I)
        if (!xr_strcmp((*I)->item().object().cNameSect(), section) && !(*I)->item().IsInvalid())
            return (*I);

    return nullptr;
}

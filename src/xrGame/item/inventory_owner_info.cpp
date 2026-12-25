//////////////////////////////////////////////////////////////////////
// inventory_owner_info.h:	для работы с сюжетной информацией
//
//////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "item/InventoryOwner.h"
#include "object/GameObject.h"
#include "base/xrMessages.h"
#include "alife/InfoPortion.h"
#include "alife/alife_registry_wrappers.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "alife/alife_registry_wrapper.h"
#include "base/definitions.h"
#include "base/game_event.h"
#include "base/known_infos.h"
#include "alife/PhraseScript.h"

void CInventoryOwner::OnEvent(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_INFO_TRANSFER:
    {
        const auto& info = event.as<GameEvent::Info>();
        if (info.known)
            OnReceiveInfo(info.id);
        else
            OnDisableInfo(info.id);
    }
    break;
    }
}

bool CInventoryOwner::OnReceiveInfo(shared_str info_id) const
{
    VERIFY(info_id.size());
    //добавить запись в реестр
    if (!m_known_info_registry->registry().objects().Add(info_id))
        return false;

    //Запустить скриптовый callback
    const CGameObject* pThisGameObject = smart_cast<const CGameObject*>(this);
    VERIFY(pThisGameObject);

    if (const InfoDefinition* info = info_definitions().find(info_id))
    {
        info->script.Action(pThisGameObject);
        for (const shared_str& outdated : info->disables)
            TransferInfo(outdated, false);
    }

    return true;
}

void CInventoryOwner::OnDisableInfo(shared_str info_id) const
{
    VERIFY(info_id.size());
//удалить запись из реестра

    m_known_info_registry->registry().objects().Remove(info_id);
}

void CInventoryOwner::TransferInfo(shared_str info_id, bool add_info) const
{
    VERIFY(info_id.size());
    if (add_info)
        OnReceiveInfo(info_id);
    else
        OnDisableInfo(info_id);
}

const KnownInfos* CInventoryOwner::GetKnownInfos() const { return m_known_info_registry->registry().objects_ptr(); }

bool CInventoryOwner::HasInfo(const shared_str& info_id) const
{
    VERIFY(info_id.size());
    const KnownInfos* known_info = GetKnownInfos();
    return known_info && known_info->Has(info_id);
}

bool CInventoryOwner::HasInfo(pcstr info_id) const
{
    const KnownInfos* known_info = GetKnownInfos();
    return known_info && known_info->Has(info_id);
}

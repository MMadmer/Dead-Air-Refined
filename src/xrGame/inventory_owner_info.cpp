//////////////////////////////////////////////////////////////////////
// inventory_owner_info.h:	для работы с сюжетной информацией
//
//////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "InventoryOwner.h"
#include "GameObject.h"
#include "xrMessages.h"
#include "ai_space.h"
#include "ai_debug.h"
#include "alife_simulator.h"
#include "alife_registry_container.h"
#include "script_game_object.h"
#include "Level.h"
#include "InfoPortion.h"
#include "alife_registry_wrappers.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "game_object_space.h"

void CInventoryOwner::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_INFO_TRANSFER:
    {
        u16 id;
        shared_str info_id;
        u8 add_info;

        P.r_u16(id); //отправитель
        P.r_stringZ(info_id); //номер полученной информации
        P.r_u8(add_info); //добавление или убирание информации

        if (add_info)
            OnReceiveInfo(info_id);
        else
            OnDisableInfo(info_id);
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

#ifdef DEBUG
    if (psAI_Flags.test(aiInfoPortion))
        Msg("[%s] Received Info [%s]", Name(), info_id.c_str());
#endif

    //Запустить скриптовый callback
    const CGameObject* pThisGameObject = smart_cast<const CGameObject*>(this);
    VERIFY(pThisGameObject);

    CInfoPortion info_portion;
    info_portion.Load(info_id);

    //запустить скриптовые функции
    info_portion.RunScriptActions(pThisGameObject);

    //выкинуть те info portions которые стали неактуальными
    for (const shared_str& name : info_portion.DisableInfos())
        TransferInfo(name, false);

    return true;
}
#ifdef DEBUG
void CInventoryOwner::DumpInfo() const
{
    const KnownInfos& known_info = m_known_info_registry->registry().objects();

    Msg("------------------------------------------");
    Msg("Start KnownInfo dump for [%s]", Name());
    for (size_t i = 0; i < known_info.Size(); ++i)
        Msg("known info[%zu]:%s", i, known_info[i].c_str());
    Msg("------------------------------------------");
}
#endif

void CInventoryOwner::OnDisableInfo(shared_str info_id) const
{
    VERIFY(info_id.size());
//удалить запись из реестра

#ifdef DEBUG
    if (psAI_Flags.test(aiInfoPortion))
        Msg("[%s] Disabled Info [%s]", Name(), info_id.c_str());
#endif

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

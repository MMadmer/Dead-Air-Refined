///////////////////////////////////////////////////////////////
// InfoDocument.cpp
// InfoDocument - документ, содержащий сюжетную информацию
///////////////////////////////////////////////////////////////
#include "StdAfx.h"
#include "interface/InfoDocument.h"
#include "xrPhysics/PhysicsShell.h"
#include "item/InventoryOwner.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/xrMessages.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "alife/xrServer_Object_Base.h"

CInfoDocument::CInfoDocument() = default;

bool CInfoDocument::net_Spawn(CSE_Abstract* DC)
{
    BOOL res = inherited::net_Spawn(DC);

    CSE_Abstract* l_tpAbstract = static_cast<CSE_Abstract*>(DC);
    CSE_ALifeItemDocument* l_tpALifeItemDocument = smart_cast<CSE_ALifeItemDocument*>(l_tpAbstract);
    R_ASSERT(l_tpALifeItemDocument);

    m_Info = l_tpALifeItemDocument->m_wDoc;

    return (res);
}

void CInfoDocument::Load(LPCSTR section) { inherited::Load(section); }
void CInfoDocument::net_Destroy() { inherited::net_Destroy(); }
void CInfoDocument::shedule_Update(u32 dt) { inherited::shedule_Update(dt); }
void CInfoDocument::UpdateCL() { inherited::UpdateCL(); }
void CInfoDocument::OnH_A_Chield()
{
    inherited::OnH_A_Chield();

    //передать информацию содержащуюся в документе
    //объекту, который поднял документ
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(H_Parent());
    if (!pInvOwner)
        return;

    //создать и отправить пакет о получении новой информации
    if (m_Info.size())
    {
        Level().Post({ GE_INFO_TRANSFER, H_Parent()->ID(), GameEvent::Info{ m_Info, true } });
    }
}

void CInfoDocument::OnH_B_Independent(bool just_before_destroy) { inherited::OnH_B_Independent(just_before_destroy); }

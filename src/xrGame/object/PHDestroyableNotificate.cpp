#include "StdAfx.h"
#include "object/PHDestroyableNotificate.h"
#include "object/PHDestroyable.h"
#include "object/Level.h"
#include "alife/xrServer_Object_Base.h"
#include "xrEngine/xr_object.h"
#include "alife/xrServer_Objects.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

void CPHDestroyableNotificate::spawn_notificate(CSE_Abstract* so)
{
    CPHDestroyableNotificator* D = nullptr;
    CSE_PHSkeleton* po = smart_cast<CSE_PHSkeleton*>(so);
    u16 id = u16(-1);
    if (po)
        id = po->get_source_id();
    if (id != u16(-1))
        D = smart_cast<CPHDestroyableNotificator*>(Level().Objects.net_Find(id));
    if (D)
        D->NotificateDestroy(this);
    po->source_id = BI_NONE;
}

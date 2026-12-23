#include "stdafx.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"

#include "xrSheduler.h"
#include "xr_object_list.h"

#include "xr_object.h"
#include "xrCore/Hitches.h"
#include "xrCore/net_utils.h"

#include "CustomHUD.h"
#include "GameFont.h"
#include "PerformanceAlert.hpp"

class fClassEQ
{
    CLASS_ID cls;

public:
    fClassEQ(CLASS_ID C) : cls(C){};
    IC bool operator()(IGameObject* O) { return cls == O->GetClassId(); }
};
#ifdef DEBUG
BOOL debug_destroy = true;
#endif

void CObjectList::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    stats.FrameEnd();
    float engineTotal = Device.GetStats().EngineTotal.result;
    float percentage = 100.0f * stats.Update.result / engineTotal;
    font.OutNext("Objects:      %2.2fms, %2.1f%%", stats.Update.result, percentage);
    font.OutNext("- crow:       %d", stats.Crows);
    font.OutNext("- active:     %d", stats.Active);
    font.OutNext("- total:      %d", stats.Total);
    if (alert && stats.Update.result > 3.0f)
        alert->Print(font, "UpdateCL  > 3ms:  %3.1f", stats.Update.result);
}

CObjectList::CObjectList()
{
    statsFrame = u32(-1);
    std::fill(std::begin(map_NETID), std::end(map_NETID), nullptr);
}

CObjectList::~CObjectList()
{
    if (!objects_active.empty() || !objects_sleeping.empty() || !destroy_queue.empty())
        Msg("! CObjectList destroyed non-empty: active %u, sleeping %u, queued %u",
            (u32)objects_active.size(), (u32)objects_sleeping.size(), (u32)destroy_queue.size());
}

IGameObject* CObjectList::FindObjectByName(shared_str name)
{
    std::shared_lock lock(objectStateMutex);
    for (auto& it : objects_active)
        if (it->cName().equal(name))
            return it;

    for (auto& it : objects_sleeping)
        if (it->cName().equal(name))
            return it;

    return nullptr;
}
IGameObject* CObjectList::FindObjectByName(pcstr name) { return FindObjectByName(shared_str(name)); }
IGameObject* CObjectList::FindObjectByCLS_ID(CLASS_ID cls)
{
    std::shared_lock lock(objectStateMutex);
    {
        Objects::iterator O = std::find_if(objects_active.begin(), objects_active.end(), fClassEQ(cls));
        if (O != objects_active.end())
            return *O;
    }
    {
        Objects::iterator O = std::find_if(objects_sleeping.begin(), objects_sleeping.end(), fClassEQ(cls));
        if (O != objects_sleeping.end())
            return *O;
    }

    return nullptr;
}

bool CObjectList::o_remove(Objects& v, IGameObject* O)
{
    Objects::iterator _i = std::find(v.begin(), v.end(), O);
    // A miss used to erase(end()) - a memmove with a negative count straight through the heap.
    // It happens when a script toggles processing on an object that is already unregistered.
    if (_i == v.end())
        return false;
    v.erase(_i);
    return true;
}

void CObjectList::o_activate(IGameObject* O)
{
    VERIFY(O && O->processing_enabled());
    {
        std::unique_lock lock(objectStateMutex);
        // Not sleeping: either already active (a double toggle) or not registered at all (a
        // script poking a torn-down object). Pushing it would double the updates or resurrect
        // a dead pointer into the update loop, so the state is left as it is.
        if (!o_remove(objects_sleeping, O))
        {
            static u32 reported = 0;
            if (reported < 8)
            {
                ++reported;
                Msg("! o_activate: [%s] is not in the sleeping list, state left unchanged", O->cName().c_str());
            }
            return;
        }
        objects_active.push_back(O);
    }
    O->MakeMeCrow();
}
void CObjectList::o_sleep(IGameObject* O)
{
    VERIFY(O && !O->processing_enabled());
    {
        std::unique_lock lock(objectStateMutex);
        if (!o_remove(objects_active, O))
        {
            static u32 reported = 0;
            if (reported < 8)
            {
                ++reported;
                Msg("! o_sleep: [%s] is not in the active list, state left unchanged", O->cName().c_str());
            }
            return;
        }
        objects_sleeping.push_back(O);
    }
    O->MakeMeCrow();
}

void CObjectList::SingleUpdate(IGameObject* O)
{
    if (Device.dwFrame == O->GetUpdateFrame())
    {
#ifdef DEBUG
#endif // #ifdef DEBUG

        return;
    }

    if (!O->processing_enabled())
    {
#ifdef DEBUG
#endif // #ifdef DEBUG

        return;
    }

    if (O->H_Parent())
        SingleUpdate(O->H_Parent());
    stats.Updated++;
    O->SetUpdateFrame(Device.dwFrame);

    O->UpdateCL();

    VERIFY3(O->GetDbgUpdateFrame() == Device.dwFrame, "Broken sequence of calls to 'UpdateCL'", O->cName().c_str());
    if (O->H_Parent() && (O->H_Parent()->getDestroy() || O->H_Root()->getDestroy()))
    {
        // Push to destroy-queue if it isn't here already
        Msg("! ERROR: incorrect destroy sequence for object[%d:%s], section[%s], parent[%d:%s]", O->ID(), O->cName().c_str(),
            O->cNameSect().c_str(), O->H_Parent()->ID(), O->H_Parent()->cName().c_str());
    }

#ifdef DEBUG
#endif // #ifdef DEBUG
}

void CObjectList::Update(bool bForce)
{
    if (statsFrame != Device.dwFrame)
    {
        statsFrame = Device.dwFrame;
        stats.FrameStart();
    }

    if (!Device.Paused() || bForce)
    {
        // Clients
        if (Device.fTimeDelta > EPS_S || bForce)
        {
            stats.Updated = 0;
            stats.Update.Begin();
            stats.Active = objects_active.size();
            stats.Total = objects_active.size() + objects_sleeping.size();

            // The marks go before the updates: an object asks for its next update out of this one.
            update_snapshot.clear();
            m_crows.take([this](const size_t id)
            {
                if (IGameObject* object = map_NETID[id])
                    update_snapshot.push_back(object);
            });
            stats.Crows = update_snapshot.size();
            if (psDeviceFlags.test(rsDisableObjectsAsCrows))
                update_snapshot.assign(objects_active.begin(), objects_active.end());

            for (IGameObject* object : update_snapshot)
            {
                SingleUpdate(object);
            }

            stats.Update.End();
        }
    }

    ProcessDestroyQueue();
}

void CObjectList::ProcessDestroyQueue()
{
    if (destroy_queue.empty())
        return;

    const Hitches::Scope work(Hitches::Work::Destroy, "links to what goes");

    // What the farewells below queue is destroyed the next time: the list they go through stays as it is.
    R_ASSERT(m_destroying.empty());
    m_destroying.swap(destroy_queue);

    // Process shared links once before individual objects handle the destruction batch.
    if (g_pGamePersistent)
        g_pGamePersistent->OnObjectsRelcaseBatch(m_destroying);

    m_told.assign(objects_active.begin(), objects_active.end());
    m_told.insert(m_told.end(), objects_sleeping.begin(), objects_sleeping.end());
    for (IGameObject* object : m_told)
        for (auto destroyed = m_destroying.rbegin(); destroyed != m_destroying.rend(); ++destroyed)
            object->net_Relcase(*destroyed);

    if (g_pGamePersistent)
        g_pGamePersistent->OnObjectsRelcaseBatchComplete();

    for (auto destroyed = m_destroying.rbegin(); destroyed != m_destroying.rend(); ++destroyed)
        g_pGameLevel->Sound->object_relcase(*destroyed);

    // A callback may unregister itself (~pure_relcase) or register a new one while this walks, and
    // unregister is swap-with-back: an iterator walks past the new end and the element swapped in
    // is skipped. So the walk is by index on a copied entry, and only advances when the slot still
    // holds the entry it just called.
    for (size_t index = 0; index < m_relcase_callbacks.size();)
    {
        const SRelcasePair entry = m_relcase_callbacks[index];
        for (IGameObject* destroyed : m_destroying)
            entry.m_Callback(destroyed);

        if (index < m_relcase_callbacks.size() && m_relcase_callbacks[index].m_ID == entry.m_ID)
            ++index;
    }

    for (IGameObject* destroyed : m_destroying)
        g_pGameLevel->pHUD->net_Relcase(destroyed);

    for (auto destroyed = m_destroying.rbegin(); destroyed != m_destroying.rend(); ++destroyed)
    {
        IGameObject* object = *destroyed;
        const shared_str section = object->cNameSect();
        const Hitches::Scope one(Hitches::Work::Destroy, section.c_str());
#ifdef DEBUG
        if (debug_destroy)
            Msg("Destroying object[%x][%x] [%d][%s] frame[%d]", smart_cast<void*>(object), object,
                object->ID(), object->cName().c_str(), Device.dwFrame);
#endif
        object->net_Destroy();
        Destroy(object);
    }

    m_destroying.clear();
}

void CObjectList::net_Register(IGameObject* O)
{
    R_ASSERT(O);
    R_ASSERT(O->ID() < no_id);

    map_NETID[O->ID()] = O;
}

void CObjectList::net_Unregister(IGameObject* O)
{
    // An object that was never spawned has no id. IDs are recycled: when a new object has already taken this ID, its
    // registration must survive the old object's teardown, so only our own slot may be cleared.
    if (O->ID() < no_id && map_NETID[O->ID()] == O)
    {
        map_NETID[O->ID()] = nullptr;
        m_crows.unmark(O->ID());
    }
}

int g_Dump_Export_Obj = 0;

u32 CObjectList::net_Export(NET_Packet* _Packet, u32 start, u32 max_object_size)
{
    if (g_Dump_Export_Obj)
        Msg("---- net_export --- ");

    NET_Packet& Packet = *_Packet;
    u32 position;
    for (; IGameObject* P = o_get_by_iterator(start); start++)
    {
        if (!P->getDestroy())
        {
            Packet.w_u16(u16(P->ID()));
            Packet.w_chunk_open8(position);
            P->net_Export(Packet);

#ifdef DEBUG
            {
                u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
                if (size >= 256)
                {
                    xrDebug::Fatal(DEBUG_INFO, "Object [%s][%d] exceed network-data limit\n size=%d, Pend=%d, Pstart=%d",
                    P->cName().c_str(), P->ID(), size, Packet.w_tell(), position);
                }
            }
#endif
            if (g_Dump_Export_Obj)
            {
                u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
                Msg("* %s : %d", P->cNameSect().c_str(), size);
            }
            Packet.w_chunk_close8(position);
            if (max_object_size >= (NET_PacketSizeLimit - Packet.w_tell()))
                break;
        }
    }
    if (g_Dump_Export_Obj)
        Msg("------------------- ");
    return start + 1;
}

int g_Dump_Import_Obj = 0;

void CObjectList::Load()
{
    if (!objects_active.empty() || !objects_sleeping.empty() || !destroy_queue.empty())
    {
        Msg("! Level load with non-empty lists: active %u, sleeping %u, queued %u - leftovers of the "
            "previous level, queue cleared",
            (u32)objects_active.size(), (u32)objects_sleeping.size(), (u32)destroy_queue.size());
        destroy_queue.clear();
    }
}

void CObjectList::Unload()
{
    // What was told to go goes the usual way; its farewells may queue more.
    while (!destroy_queue.empty())
        ProcessDestroyQueue();

    if (objects_sleeping.size() || objects_active.size())
        Msg("! objects-leaked: %d", objects_sleeping.size() + objects_active.size());

    // Destroy objects
    while (objects_sleeping.size())
    {
        IGameObject* O = objects_sleeping.back();
        Msg("! [%x] s[%4d]-[%s]-[%s]", O, O->ID(), O->cNameSect().c_str(), O->cName().c_str());
        O->setDestroy(true);

#ifdef DEBUG
        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), O->cName().c_str());
#endif
        O->net_Destroy();
        Destroy(O);
    }
    while (objects_active.size())
    {
        IGameObject* O = objects_active.back();
        Msg("! [%x] a[%4d]-[%s]-[%s]", O, O->ID(), O->cNameSect().c_str(), O->cName().c_str());
        O->setDestroy(true);

#ifdef DEBUG
        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), O->cName().c_str());
#endif
        O->net_Destroy();
        Destroy(O);
    }

    // both loops above setDestroy(true) - which queues the object - then destroy it;
    // the queue was left holding dangling entries to the just-destroyed objects
    if (!destroy_queue.empty())
    {
        Msg("~ Destroy queue at unload: %u records to already-destroyed objects, cleared",
            (u32)destroy_queue.size());
        destroy_queue.clear();
    }
}

IGameObject* CObjectList::Create(pcstr name)
{
    IGameObject* O = g_pGamePersistent->ObjectPool.create(name);
    std::unique_lock lock(objectStateMutex);
    objects_sleeping.push_back(O);
    return O;
}

void CObjectList::Destroy(IGameObject* game_obj)
{
    if (!game_obj)
        return;
    net_Unregister(game_obj);

    {
        std::unique_lock lock(objectStateMutex);
        if (!o_remove(objects_active, game_obj) && !o_remove(objects_sleeping, game_obj))
            FATAL("! Unregistered object being destroyed");
    }

    g_pGamePersistent->ObjectPool.destroy(game_obj);
}

void CObjectList::relcase_register(RELCASE_CALLBACK cb, int* ID)
{
#ifdef DEBUG
    RELCASE_CALLBACK_VEC::iterator It = std::find(m_relcase_callbacks.begin(), m_relcase_callbacks.end(), cb);
    VERIFY(It == m_relcase_callbacks.end());
#endif
    *ID = m_relcase_callbacks.size();
    m_relcase_callbacks.push_back(SRelcasePair(ID, cb));
}

void CObjectList::relcase_unregister(int* ID)
{
    // A stale or repeated unregister used to write past the vector; VERIFY is gone in release.
    if (!ID || *ID < 0 || size_t(*ID) >= m_relcase_callbacks.size() || m_relcase_callbacks[*ID].m_ID != ID)
    {
        static u32 reported = 0;
        if (++reported <= 5)
            Msg("! relcase_unregister skipped: index %d with %u entries", ID ? *ID : -1, u32(m_relcase_callbacks.size()));
        return;
    }
    m_relcase_callbacks[*ID] = m_relcase_callbacks.back();
    *m_relcase_callbacks.back().m_ID = *ID;
    m_relcase_callbacks.pop_back();
}

void CObjectList::dump_list(Objects& v, pcstr reason)
{
#ifdef DEBUG
    for (auto& it : v)
        Msg("%x - name [%s] ID[%d] parent[%s] getDestroy()=[%s]", it, it->cName().c_str(), it->ID(),
        it->H_Parent() ? it->H_Parent()->cName().c_str() : "", it->getDestroy() ? "yes" : "no");
#endif // #ifdef DEBUG
}

bool CObjectList::dump_all_objects()
{
    dump_list(destroy_queue, "destroy_queue");
    dump_list(objects_active, "objects_active");
    dump_list(objects_sleeping, "objects_sleeping");
    return false;
}

void CObjectList::register_object_to_destroy(IGameObject* object_to_destroy)
{
    VERIFY(!registered_object_to_destroy(object_to_destroy));

    // A child told of its end queues itself and its own children, so the lock is not held over that.
    Objects children;
    {
        std::unique_lock lock(objectStateMutex);
        destroy_queue.push_back(object_to_destroy);

        const auto collect = [&children, object_to_destroy](const Objects& objects)
        {
            for (IGameObject* object : objects)
                if (!object->getDestroy() && object->H_Parent() == object_to_destroy)
                    children.push_back(object);
        };
        collect(objects_active);
        collect(objects_sleeping);
    }

    for (IGameObject* child : children)
    {
        if (child->getDestroy())
            continue;
        Msg("setDestroy called, but not-destroyed child found parent[%d] child[%d]", object_to_destroy->ID(), child->ID());
        child->setDestroy(true);
    }
}

#ifdef DEBUG
bool CObjectList::registered_object_to_destroy(const IGameObject* object_to_destroy) const
{
    const auto holds = [object_to_destroy](const Objects& objects)
    {
        return std::find(objects.begin(), objects.end(), object_to_destroy) != objects.end();
    };
    return holds(destroy_queue) || holds(m_destroying);
}
#endif // DEBUG

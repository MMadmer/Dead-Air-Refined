#ifndef __XR_OBJECT_LIST_H__
#define __XR_OBJECT_LIST_H__

#include "IdMarks.h"

#include <shared_mutex>

#ifdef DEBUG
extern BOOL debug_destroy;
#endif

class IGameObject;
class NET_Packet;

class CObjectList
{
public:
    struct ObjectUpdateStatistics
    {
    public:
        CStatTimer Update;
        u32 Updated;
        u32 Crows;
        u32 Active;
        u32 Total;

        IC void FrameStart()
        {
            Update.FrameStart();
            Updated = 0;
            Crows = 0;
            Active = 0;
            Total = 0;
        }

        IC void FrameEnd() { Update.FrameEnd(); }
    };

private:
    static constexpr u16 no_id = 0xffff;

    IGameObject* map_NETID[no_id];
    using Objects = xr_vector<IGameObject*>;
    // The lists are changed under the lock by the thread that owns the frame, which reads them without it; every other
    // thread reads them under it.
    Objects destroy_queue;
    Objects objects_active;
    Objects objects_sleeping;
    mutable std::shared_mutex objectStateMutex;
    // The objects the next update takes, marked by whatever comes near them, looks at them or draws them.
    IdMarks<no_id> m_crows;
    // What the walks over the objects go through: a call may activate, put to sleep or queue an object meanwhile.
    Objects update_snapshot;
    Objects m_told;
    Objects m_destroying;
    ObjectUpdateStatistics stats;
    u32 statsFrame;

public:
    using RELCASE_CALLBACK = Delegate<void(IGameObject*)>;
    struct SRelcasePair
    {
        int* m_ID;
        RELCASE_CALLBACK m_Callback;
        SRelcasePair(int* id, RELCASE_CALLBACK cb) : m_ID(id), m_Callback(cb) {}
        bool operator==(const RELCASE_CALLBACK& cb) const { return m_Callback == cb; }
    };
    using RELCASE_CALLBACK_VEC = xr_vector<SRelcasePair>;
    RELCASE_CALLBACK_VEC m_relcase_callbacks;

    void relcase_register(RELCASE_CALLBACK, int*);
    void relcase_unregister(int*);

public:
    const ObjectUpdateStatistics& GetStats()
    {
        stats.FrameEnd();
        return stats;
    }
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);
    // methods
    CObjectList();
    ~CObjectList();

    IGameObject* FindObjectByName(shared_str name);
    IGameObject* FindObjectByName(pcstr name);
    IGameObject* FindObjectByCLS_ID(CLASS_ID cls);

    void Load();
    void Unload();

    IGameObject* Create(pcstr name);
    void Destroy(IGameObject* O);

private:
    void SingleUpdate(IGameObject* O);

public:
    void Update(bool bForce);
    void ProcessDestroyQueue();

    void net_Register(IGameObject* O);
    void net_Unregister(IGameObject* O);

    u32 net_Export(NET_Packet* P, u32 _start, u32 _count); // return next start

    ICF IGameObject* net_Find(u16 ID) const
    {
        if (ID == u16(-1))
            return (nullptr);

        return (map_NETID[ID]);
    }

    // From any thread: the object is updated the next time.
    void o_crow(u16 id)
    {
        if (id != no_id)
            m_crows.mark(id);
    }
    bool o_remove(Objects& v, IGameObject* O);
    void o_activate(IGameObject* O);
    void o_sleep(IGameObject* O);

    [[nodiscard]]
    IC u32 o_count() const
    {
        std::shared_lock lock(objectStateMutex);
        return u32(objects_active.size() + objects_sleeping.size());
    }

    IC IGameObject* o_get_by_iterator(u32 _it)
    {
        std::shared_lock lock(objectStateMutex);
        if (_it < objects_active.size())
            return objects_active[_it];

        _it -= static_cast<u32>(objects_active.size());
        if (_it < objects_sleeping.size())
            return objects_sleeping[_it];

        return nullptr;
    }
    bool dump_all_objects();

public:
    void register_object_to_destroy(IGameObject* object_to_destroy);
#ifdef DEBUG
    bool registered_object_to_destroy(const IGameObject* object_to_destroy) const;
#endif // #ifdef DEBUG

private:
    static void dump_list(Objects& v, pcstr reason);
};

#endif //__XR_OBJECT_LIST_H__

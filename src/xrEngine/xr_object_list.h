#ifndef __XR_OBJECT_LIST_H__
#define __XR_OBJECT_LIST_H__

#include "FrameShare.h"
#include "IdMarks.h"
#include "ObjectRef.h"

#include <shared_mutex>
#include <span>

#ifdef DEBUG
extern BOOL debug_destroy;
#endif

class IGameObject;

class CObjectList
{
public:
    // Those about to go, whole still, in the order they were told to.
    using Farewell = Delegate<void(std::span<IGameObject* const>)>;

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
    static constexpr u16 no_id = ObjectTable::no_id;

    using Objects = xr_vector<IGameObject*>;
    // The lists are changed under the lock by the thread that owns the frame, which reads them without it; every other
    // thread reads them under it.
    Objects destroy_queue;
    Objects objects_active;
    Objects objects_sleeping;
    mutable std::shared_mutex objectStateMutex;
    // The objects the next update takes, marked by whatever comes near them, looks at them or draws them.
    IdMarks<no_id> m_crows;
    Farewell m_farewell;
    IdMarks<no_id> m_registered;
    // What the walks over the objects go through: a call may activate, put to sleep or queue an object meanwhile.
    Objects update_snapshot;
    xr_vector<u16> m_last; // by id: the destroyed ones go before their turn
    Objects m_destroying;
    FrameShare m_destroy_share{ 0.002f };
    ObjectUpdateStatistics stats;
    u32 statsFrame;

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

    // Passes by those told to go: a name may belong to the next one already.
    IGameObject* FindObjectByName(shared_str name);
    IGameObject* FindObjectByName(pcstr name);
    IGameObject* FindObjectByCLS_ID(CLASS_ID cls);

    void Load();
    void Unload();

    IGameObject* Create(pcstr name);
    void Destroy(IGameObject* O);

    // The frame update of one object now, unless it has had it.
    void SingleUpdate(IGameObject* O);

private:
    // What a frame has time for, in the order they were told to go.
    void DestroyDue();
    void DestroyFirst(size_t count);

public:
    // The frame update of the objects that asked for one, by their ids, a carrier before what it carries. `last` with all
    // it carries waits for UpdateLast. Those who were told to go are not updated, and go when the others are done.
    void Update(IGameObject* last = nullptr);
    [[nodiscard]] bool LastWaits() const { return !m_last.empty(); }
    void UpdateLast();
    // All who were told to go, at once.
    void ProcessDestroyQueue();

    void net_Register(IGameObject* O);
    void net_Unregister(IGameObject* O);

    ICF IGameObject* net_Find(u16 ID) const { return g_objects.find(ID); }

    // The objects that follow an id, round and round the ids: `count` of them, none twice. Answers the id of the last.
    template <typename Function>
    [[nodiscard]] u16 o_follow(u16 last, u32 count, Function&& function) const
    {
        return u16(m_registered.follow(last, count, [&](const size_t id)
        {
            if (IGameObject* const object = net_Find(u16(id)))
                function(*object);
        }));
    }

    // From any thread: the object is updated the next time.
    void o_crow(u16 id)
    {
        if (id != no_id)
            m_crows.mark(id);
    }
    // Called once for all who go together, before anybody who watches one of them (ObjectRef.h) is told. It is for the
    // scripts, which are promised to hear of every object; nothing of the engine's own needs it.
    void o_farewell(const Farewell& farewell) { m_farewell = farewell; }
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

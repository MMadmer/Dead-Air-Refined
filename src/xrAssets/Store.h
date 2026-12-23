// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The assets of one kind by their names (docs/dead-air/ASSETS.md). One that several threads ask for at once is made by one of
// them while the others wait. One that nobody uses any more stays until its room is needed or its level goes.
//
// Traits: static std::atomic<u32>& users(Asset&); static size_t bytes(const Asset&); static void destroy(Asset*).
// The count of users is the asset's own: whoever holds one may add another without the store.
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Hitches.h"
#include "xrCore/xrstring.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace Assets
{
template <typename Asset, typename Traits>
class Store
{
public:
    Store() = default;
    ~Store() { drop_unused([](const shared_str&, const Asset&) { return true; }); }
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    // The asset of that name with one user more; a new one is what `make` returns, null when there is none.
    template <typename Make>
    [[nodiscard]] Asset* take(const shared_str& name, Make&& make)
    {
        std::unique_lock guard(m_lock);
        for (;;)
        {
            Slot& slot = m_slots[name];
            if (slot.asset)
                return use(slot);
            if (!slot.making)
            {
                slot.making = true;
                guard.unlock();
                Asset* const asset = make();
                guard.lock();
                if (asset)
                {
                    slot.asset = asset;
                    slot.making = false;
                    slot.bytes = Traits::bytes(*asset);
                    m_bytes += slot.bytes;
                    use(slot);
                }
                else
                    m_slots.erase(name);
                m_made.notify_all();
                return asset;
            }
            const Hitches::Wait wait(Hitches::For::Loads);
            m_made.wait(guard);
        }
    }

    // One that is there, with one user more, or null.
    [[nodiscard]] Asset* find(const shared_str& name)
    {
        const std::lock_guard guard(m_lock);
        const auto it = m_slots.find(name);
        return it != m_slots.end() && it->second.asset ? use(it->second) : nullptr;
    }

    // The game thread's, now and then: destroys what has had no user for `keep_ms`, the longest first, while all of them
    // weigh more than `room` bytes. Without a user is what a call before this one found so.
    u32 sweep(u32 now_ms, size_t room, u32 keep_ms)
    {
        struct Idle
        {
            shared_str name;
            u32 for_ms;
        };
        xr_vector<Asset*> gone;
        {
            const std::lock_guard guard(m_lock);
            xr_vector<Idle> idle;
            for (auto& [name, slot] : m_slots)
            {
                if (!slot.asset || Traits::users(*slot.asset).load(std::memory_order_acquire))
                    slot.unused = false;
                else if (!slot.unused)
                {
                    slot.unused = true;
                    slot.since_ms = now_ms;
                }
                else if (m_bytes > room && now_ms - slot.since_ms >= keep_ms)
                    idle.push_back({name, now_ms - slot.since_ms});
            }
            std::sort(idle.begin(), idle.end(), [](const Idle& a, const Idle& b) { return a.for_ms > b.for_ms; });
            for (const Idle& one : idle)
            {
                if (m_bytes <= room)
                    break;
                gone.push_back(let_go(m_slots.find(one.name)));
            }
        }
        for (Asset* asset : gone)
            Traits::destroy(asset);
        return u32(gone.size());
    }

    // The game thread's: destroys those without a user that `which` takes.
    template <typename Which>
    u32 drop_unused(Which&& which)
    {
        xr_vector<Asset*> gone;
        {
            const std::lock_guard guard(m_lock);
            for (auto it = m_slots.begin(); it != m_slots.end();)
            {
                const auto one = it++;
                Asset* const asset = one->second.asset;
                if (asset && !Traits::users(*asset).load(std::memory_order_acquire) && which(one->first, *asset))
                    gone.push_back(let_go(one));
            }
        }
        for (Asset* asset : gone)
            Traits::destroy(asset);
        return u32(gone.size());
    }

    // In the order of the names. The store is locked meanwhile.
    template <typename Each>
    void for_each(Each&& each)
    {
        const std::lock_guard guard(m_lock);
        xr_vector<shared_str> names;
        names.reserve(m_slots.size());
        for (const auto& [name, slot] : m_slots)
            if (slot.asset)
                names.push_back(name);
        std::sort(names.begin(), names.end(), [](const shared_str& a, const shared_str& b) { return xr_strcmp(a, b) < 0; });
        for (const shared_str& name : names)
            each(name, *m_slots.find(name)->second.asset);
    }

    // What an asset weighs changes when more of it is made.
    void weigh(const shared_str& name)
    {
        const std::lock_guard guard(m_lock);
        const auto it = m_slots.find(name);
        if (it == m_slots.end() || !it->second.asset)
            return;
        const size_t bytes = Traits::bytes(*it->second.asset);
        m_bytes += bytes - it->second.bytes;
        it->second.bytes = bytes;
    }

    [[nodiscard]] size_t bytes() const
    {
        const std::lock_guard guard(m_lock);
        return m_bytes;
    }

private:
    struct Slot
    {
        Asset* asset{};
        size_t bytes{};
        u32 since_ms{};
        bool making{};
        bool unused{};
    };
    // Its nodes stay where they are while others come and go.
    using Slots = xr_node_hash_map<shared_str, Slot, std::hash<shared_str>>;

    Asset* use(Slot& slot)
    {
        slot.unused = false;
        Traits::users(*slot.asset).fetch_add(1, std::memory_order_relaxed);
        return slot.asset;
    }

    Asset* let_go(typename Slots::iterator it)
    {
        Asset* const asset = it->second.asset;
        m_bytes -= it->second.bytes;
        m_slots.erase(it);
        return asset;
    }

    mutable std::mutex m_lock;
    std::condition_variable m_made;
    Slots m_slots;
    size_t m_bytes{};
};
} // namespace Assets

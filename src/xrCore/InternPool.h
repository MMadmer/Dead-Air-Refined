// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <utility>

// Blocks of bytes kept once each. A Node counts its references (dwReference), keeps the hash and the length of its bytes
// (dwHash, dwLength), a link (next) and the bytes behind itself (value). One without references stays until clean().
//
// The pool is cut by the hash into parts with a lock each, so threads that load at once do not queue for one. A block
// that is there already - most of the calls - is found and taken under the shared side of its lock; clean() holds the
// exclusive one, so it never frees a block somebody is about to take. Nothing is allocated under a lock: an allocation
// that fails calls clean() on its own thread.
template <typename Node>
class InternPool
{
public:
    InternPool() = default;
    InternPool(const InternPool&) = delete;
    InternPool& operator=(const InternPool&) = delete;

    // The block of these bytes with a reference taken for the caller. `tail` zero bytes follow a block made here.
    [[nodiscard]] Node* dock(u32 hash, const void* bytes, u32 length, size_t tail)
    {
        Part& part = m_parts[hash % PARTS];
        size_t chains = 0;
        {
            const std::shared_lock guard(part.lock);
            if (Node* const known = part.take(hash, bytes, length))
                return known;
            if (part.count >= part.chains.size())
                chains = std::max<size_t>(64, part.chains.size() * 2);
        }

        xr_vector<Node*> wider(chains);
        auto* added = static_cast<Node*>(xr_malloc(sizeof(Node) + length + tail));
        new (&added->dwReference) std::atomic<u32>(1);
        added->dwHash = hash;
        added->dwLength = length;
        std::memcpy(added->value(), bytes, length);
        std::memset(added->value() + length, 0, tail);
        Node* known;
        {
            const std::unique_lock guard(part.lock);
            known = part.take(hash, bytes, length);
            if (!known)
                part.insert(added, wider);
        }
        if (!known)
            return added;
        xr_free(added);
        return known;
    }

    // The same for a block that is there already; nothing is made of one that is not.
    [[nodiscard]] Node* find(u32 hash, const void* bytes, u32 length)
    {
        Part& part = m_parts[hash % PARTS];
        const std::shared_lock guard(part.lock);
        return part.take(hash, bytes, length);
    }

    // Frees the blocks without references: how many went and how many are left.
    std::pair<size_t, size_t> clean()
    {
        size_t freed = 0, alive = 0;
        for (Part& part : m_parts)
        {
            const std::unique_lock guard(part.lock);
            for (Node*& first : part.chains)
            {
                for (Node** link = &first; Node* node = *link;)
                {
                    if (node->dwReference.load(std::memory_order_acquire))
                    {
                        link = &node->next;
                        continue;
                    }
                    *link = node->next;
                    xr_free(node);
                    --part.count;
                    ++freed;
                }
            }
            alive += part.count;
        }
        return {freed, alive};
    }

    // Shows every block under the shared side of its lock: `visit` allocates nothing.
    void for_each(auto&& visit) const
    {
        for (const Part& part : m_parts)
        {
            const std::shared_lock guard(part.lock);
            for (const Node* node : part.chains)
            {
                for (; node; node = node->next)
                    visit(*node);
            }
        }
    }

private:
    static constexpr u32 PARTS = 64;

    struct alignas(64) Part
    {
        mutable std::shared_mutex lock;
        xr_vector<Node*> chains; // a power of two of them
        size_t count{};

        Node*& chain(u32 hash) { return chains[(hash / PARTS) & (chains.size() - 1)]; }

        Node* find(u32 hash, const void* bytes, u32 length)
        {
            if (chains.empty())
                return nullptr;
            for (Node* node = chain(hash); node; node = node->next)
            {
                if (node->dwHash == hash && node->dwLength == length && !std::memcmp(node->value(), bytes, length))
                    return node;
            }
            return nullptr;
        }

        Node* take(u32 hash, const void* bytes, u32 length)
        {
            Node* const known = find(hash, bytes, length);
            if (known)
                known->dwReference.fetch_add(1, std::memory_order_relaxed);
            return known;
        }

        void insert(Node* node, xr_vector<Node*>& wider)
        {
            if (wider.size() > chains.size())
            {
                chains.swap(wider);
                for (Node* it : wider)
                {
                    while (it)
                        link(std::exchange(it, it->next));
                }
            }
            link(node);
            ++count;
        }

        void link(Node* node)
        {
            Node*& first = chain(node->dwHash);
            node->next = first;
            first = node;
        }
    };

    Part m_parts[PARTS];
};

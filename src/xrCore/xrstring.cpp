#include "stdafx.h"
#pragma hdrstop

#include "xrstring.h"
#include "xrCommon/xr_hash.h"
#include "xrCore/_std_extensions.h"

#include "FS_impl.h"

#include <mutex>
#include <new>
#include <shared_mutex>

str_container* g_pStringContainer = nullptr;
bool g_shared_str_debug = false;

void shared_str_report_reference_underflow(const str_value* node)
{
    // Keep the pool usable: log the first few offenders instead of tearing the process down.
    static std::atomic<u32> reported{};
    if (reported.fetch_add(1, std::memory_order_relaxed) < 16)
        Msg("! shared_str: reference underflow on node[%p]", static_cast<const void*>(node));
}

// The pool is cut by the hash into parts with a lock each, so threads that load at once do not queue for one. A string
// that is there already - most of the calls - is found and taken under the shared side of its lock; clean() holds the
// exclusive one, so it never frees a string somebody is about to take.
struct str_container_impl
{
    static constexpr u32 PART_BITS = 6;

    struct alignas(64) Part
    {
        mutable std::shared_mutex lock;
        xr_vector<str_value*> chains; // a power of two of them
        size_t count{};

        str_value*& chain(const u32 hash) { return chains[(hash >> PART_BITS) & (chains.size() - 1)]; }

        str_value* find(const u32 hash, const std::string_view text)
        {
            if (chains.empty())
                return nullptr;
            for (str_value* it = chain(hash); it; it = it->next)
            {
                if (it->dwHash == hash && it->dwLength == text.size() && !std::memcmp(it->value, text.data(), text.size()))
                    return it;
            }
            return nullptr;
        }

        void insert(str_value* value)
        {
            if (count == chains.size())
                grow();
            str_value*& first = chain(value->dwHash);
            value->next = first;
            first = value;
            ++count;
        }

        void grow()
        {
            const xr_vector<str_value*> before = std::exchange(chains, xr_vector<str_value*>(std::max<size_t>(64, chains.size() * 2)));
            for (str_value* it : before)
            {
                while (it)
                {
                    str_value* const next = it->next;
                    str_value*& first = chain(it->dwHash);
                    it->next = first;
                    first = it;
                    it = next;
                }
            }
        }
    };

    Part parts[1 << PART_BITS];

    static u32 hash(const std::string_view text) { return static_cast<u32>(xr_hash_string(text)); }
    static bool intact(const str_value& value)
    {
        return value.dwLength == xr_strlen(value.value) && hash({ value.value, value.dwLength }) == value.dwHash;
    }

    void for_each(auto&& visit) const
    {
        for (const Part& part : parts)
        {
            const std::shared_lock guard(part.lock);
            for (const str_value* it : part.chains)
            {
                for (; it; it = it->next)
                    visit(*it);
            }
        }
    }
};

str_container::str_container() : impl(xr_new<str_container_impl>()) {}

str_value* str_container::dock(pcstr value) const
{
    if (!value)
        return nullptr;

    const std::string_view text(value);
    VERIFY(text.size() < std::numeric_limits<u32>::max());
    const u32 hash = str_container_impl::hash(text);
    str_container_impl::Part& part = impl->parts[hash & ((1 << str_container_impl::PART_BITS) - 1)];

    const auto take = [&]() -> str_value*
    {
        str_value* const known = part.find(hash, text);
        if (known)
            known->dwReference.fetch_add(1, std::memory_order_relaxed);
        return known;
    };

    {
        const std::shared_lock guard(part.lock);
        if (str_value* const known = take())
            return known;
    }

    const std::unique_lock guard(part.lock);
    if (str_value* const known = take())
        return known;

    auto* const added = static_cast<str_value*>(xr_malloc(sizeof(str_value) + text.size() + 1));
    // Raw storage: the counter comes to life owning the caller's reference.
    new (&added->dwReference) std::atomic<u32>(1);
    added->dwLength = static_cast<u32>(text.size());
    added->dwHash = hash;
    std::memcpy(added->value, value, text.size() + 1);
    part.insert(added);
    return added;
}

void str_container::clean() const
{
    // -str_debug: a sweep right before recycling proves whether pooled strings were written over in place.
    if (g_shared_str_debug)
        verify();

    size_t freed = 0, alive = 0;
    for (str_container_impl::Part& part : impl->parts)
    {
        const std::unique_lock guard(part.lock);
        for (str_value*& first : part.chains)
        {
            for (str_value** link = &first; str_value* value = *link;)
            {
                if (value->dwReference.load(std::memory_order_acquire))
                {
                    link = &value->next;
                    continue;
                }
                *link = value->next;
                xr_free(value);
                --part.count;
                ++freed;
            }
        }
        alive += part.count;
    }
    if (g_shared_str_debug)
        Msg("* [x-ray]: str_debug: clean freed[%zu] nodes, alive[%zu]", freed, alive);
}

void str_container::verify() const
{
    Msg("strings verify started");
    impl->for_each([](const str_value& value)
    {
        R_ASSERT3(str_container_impl::intact(value), "CorePanic: read-only memory corruption (shared_strings)", value.value);
    });
    Msg("strings verify completed");
}

// Non-fatal: counts the strings somebody wrote over in place and names the first few, so a corruption report carries
// the evidence instead of a description.
size_t str_container::verify_report() const
{
    size_t corrupted = 0;
    impl->for_each([&](const str_value& value)
    {
        if (str_container_impl::intact(value))
            return;
        if (++corrupted <= 5)
            Msg("! shared string stomped: ref[%u] len[%u/%zu] : %.96s", value.dwReference.load(std::memory_order_relaxed),
                value.dwLength, xr_strlen(value.value), value.value);
    });
    return corrupted;
}

std::pair<size_t, size_t> str_container::stat_economy() const
{
    size_t bytes = 0, count = 0;
    impl->for_each([&](const str_value& value)
    {
        ++count;
        if (const u32 references = value.dwReference.load(std::memory_order_relaxed); references > 1)
            bytes += size_t(references - 1) * (value.dwLength + 1);
    });
    return { bytes, count };
}

str_container::~str_container()
{
    clean();
    xr_delete(impl);
}

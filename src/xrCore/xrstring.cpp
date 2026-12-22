#include "stdafx.h"
#pragma hdrstop // Huh?

#include "xrstring.h"
#include "Threading/Lock.hpp"
#include "xrCore/_std_extensions.h"

#include "FS_impl.h"
#include <SDL3/SDL.h>

#include <new>

XRCORE_API str_container* g_pStringContainer = nullptr;
XRCORE_API bool g_shared_str_debug = false;

void shared_str_report_reference_underflow(const str_value* node)
{
    // Keep the pool usable: log the first few offenders instead of tearing the process down.
    static std::atomic<u32> reported{};
    if (reported.fetch_add(1, std::memory_order_relaxed) < 16)
        Msg("! shared_str: reference underflow on node[%p]", static_cast<const void*>(node));
}

struct str_container_impl
{
    Lock cs;
    static constexpr size_t buffer_size = 1024u * 256u;
    str_value* buffer[buffer_size];
    int num_docs;

    str_container_impl()
    {
        num_docs = 0;
        ZeroMemory(buffer, sizeof(buffer));
    }

    str_value* find(u32 crc, u32 length, pcstr str) const
    {
        str_value* candidate = buffer[crc % buffer_size];
        while (candidate)
        {
            if (candidate->dwCRC == crc && candidate->dwLength == length &&
                !memcmp(candidate->value, str, length))
            {
                return candidate;
            }

            candidate = candidate->next;
        }

        return nullptr;
    }

    void insert(str_value* value)
    {
        str_value** element = &buffer[value->dwCRC % buffer_size];
        value->next = *element;
        *element = value;
    }

    std::pair<size_t, size_t> clean()
    {
        size_t freed{}, alive{};
        for (size_t i = 0; i < buffer_size; ++i)
        {
            str_value** current = &buffer[i];

            while (*current != nullptr)
            {
                str_value* value = *current;
                // Revivals happen exclusively in dock() under the container lock held here,
                // so a zero count observed now cannot be acquired concurrently.
                if (!value->dwReference.load(std::memory_order_acquire))
                {
                    *current = value->next;
                    xr_free(value);
                    ++freed;
                }
                else
                {
                    ++alive;
                    current = &value->next;
                }
            }
        }
        return { freed, alive };
    }

    void verify() const
    {
        Msg("strings verify started");
        for (size_t i = 0; i < buffer_size; ++i)
        {
            const str_value* value = buffer[i];
            while (value)
            {
                const auto crc = crc32(value->value, value->dwLength);
                string32 crc_str;
                R_ASSERT3(crc == value->dwCRC, "CorePanic: read-only memory corruption (shared_strings)",
                    xr_itoa(value->dwCRC, crc_str, 16));
                R_ASSERT3(value->dwLength == xr_strlen(value->value),
                    "CorePanic: read-only memory corruption (shared_strings, internal structures)", value->value);
                value = value->next;
            }
        }
        Msg("strings verify completed");
    }

    // Non-fatal integrity sweep for the periodic stats: counts docked nodes whose stored CRC or
    // length no longer matches their bytes - i.e. somebody wrote into pooled string memory - and
    // names the first few, so a corruption report carries the evidence instead of a description.
    size_t verify_report() const
    {
        size_t corrupted = 0;
        for (size_t i = 0; i < buffer_size; ++i)
        {
            const str_value* value = buffer[i];
            while (value)
            {
                const bool crc_ok = crc32(value->value, value->dwLength) == value->dwCRC;
                const bool len_ok = value->dwLength == xr_strlen(value->value);
                if (!crc_ok || !len_ok)
                {
                    ++corrupted;
                    if (corrupted <= 5)
                        Msg("! shared string stomped: ref[%u] len[%u/%zu] crc[%s] : %.96s",
                            value->dwReference.load(std::memory_order_relaxed), value->dwLength,
                            xr_strlen(value->value), crc_ok ? "ok" : "BAD", value->value);
                }
                value = value->next;
            }
        }
        return corrupted;
    }

    void dump(FILE* f) const
    {
        for (size_t i = 0; i < buffer_size; ++i)
        {
            str_value* value = buffer[i];
            while (value)
            {
                fprintf(f, "ref[%4u]-len[%3u]-crc[%8X] : %s\n",
                    value->dwReference.load(std::memory_order_relaxed), value->dwLength, value->dwCRC,
                    value->value);
                value = value->next;
            }
        }
    }

    void dump(IWriter* f) const
    {
        for (size_t i = 0; i < buffer_size; ++i)
        {
            str_value* value = buffer[i];
            string4096 temp;
            while (value)
            {
                xr_sprintf(temp, sizeof(temp), "ref[%4u]-len[%3u]-crc[%8X] : %s\n",
                    value->dwReference.load(std::memory_order_relaxed), value->dwLength,
                    value->dwCRC, value->value);
                f->w_string(temp);
                value = value->next;
            }
        }
    }

    std::pair<size_t, size_t> stat_economy() const
    {
        size_t bytes{}, count{};
        for (size_t i = 0; i < buffer_size; ++i)
        {
            const str_value* value = buffer[i];
            while (value)
            {
                ++count;
                const u32 references = value->dwReference.load(std::memory_order_relaxed);
                if (references > 1)
                    bytes += (references - 1) * (value->dwLength + 1);
                value = value->next;
            }
        }
        return { bytes, count };
    }
};

str_container::str_container() :
    impl(xr_new<str_container_impl>())
{}

str_value* str_container::dock(pcstr value) const
{
    if (!value)
        return nullptr;

    // calc len
    const auto s_len = xr_strlen(value);
    const auto s_len_with_zero = s_len + 1;
    // The x86 header was smaller, so its page-size check rejected valid Dead Air strings only after moving to x64.
    VERIFY(s_len <= std::numeric_limits<u32>::max());

    const u32 length = static_cast<u32>(s_len);
    const u32 crc = crc32(value, s_len);

    impl->cs.Enter();

    // search
    str_value* result = impl->find(crc, length, value);

#ifdef DEBUG
    const bool is_leaked_string = !xr_strcmp(value, "enter leaked string here");
#endif // DEBUG

    // it may be the case, string is not found or has "non-exact" match
    if (!result
#ifdef DEBUG
        || is_leaked_string
#endif // DEBUG
        )
    {
        result = static_cast<str_value*>(xr_malloc(sizeof(str_value) + s_len_with_zero));

#ifdef DEBUG
        static int num_leaked_string = 0;
        if (is_leaked_string)
        {
            ++num_leaked_string;
            Msg("leaked_string: %d 0x%08x", num_leaked_string, result);
        }
#endif // DEBUG

        // Raw storage from xr_malloc: bring the atomic to life already owning the caller's reference.
        new (&result->dwReference) std::atomic<u32>(1);
        result->dwLength = length;
        result->dwCRC = crc;
        CopyMemory(result->value, value, s_len_with_zero);

        impl->insert(result);
    }
    else
    {
        // Acquire under the container lock: clean() holds the same lock, so it can never sweep
        // a zero-reference node between the lookup above and this revival.
        result->dwReference.fetch_add(1, std::memory_order_relaxed);
    }
    impl->cs.Leave();

    return result;
}

void str_container::clean() const
{
    impl->cs.Enter();
    // -str_debug: a CRC sweep right before recycling proves whether docked nodes were stomped in place.
    if (g_shared_str_debug)
        impl->verify();
    const auto [freed, alive] = impl->clean();
    if (g_shared_str_debug)
        Msg("* [x-ray]: str_debug: clean freed[%zu] nodes, alive[%zu]", freed, alive);
    impl->cs.Leave();
}

void str_container::verify() const
{
    impl->cs.Enter();
    impl->verify();
    impl->cs.Leave();
}

size_t str_container::verify_report() const
{
    impl->cs.Enter();
    const size_t corrupted = impl->verify_report();
    impl->cs.Leave();
    return corrupted;
}

void str_container::dump() const
{
    impl->cs.Enter();
    FILE* F = fopen("d:\\$str_dump$.txt", "w");
    impl->dump(F);
    fclose(F);
    impl->cs.Leave();
}

void str_container::dump(IWriter* W) const
{
    impl->cs.Enter();
    impl->dump(W);
    impl->cs.Leave();
}

std::pair<size_t, size_t> str_container::stat_economy() const
{
    impl->cs.Enter();
    const auto [bytes, count] = impl->stat_economy();
    impl->cs.Leave();
    return { bytes, count };
}

str_container::~str_container()
{
    clean();
    // dump ();
    xr_delete(impl);
}


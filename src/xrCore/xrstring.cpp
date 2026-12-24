#include "stdafx.h"
#pragma hdrstop

#include "xrstring.h"
#include "xrCommon/xr_hash.h"
#include "xrCore/_std_extensions.h"

#include "InternPool.h"

#include <span>

str_container* g_pStringContainer = nullptr;
bool g_shared_str_debug = false;

void shared_str_report_reference_underflow(const str_value* node)
{
    // Keep the pool usable: log the first few offenders instead of tearing the process down.
    static std::atomic<u32> reported{};
    if (reported.fetch_add(1, std::memory_order_relaxed) < 16)
        Msg("! shared_str: reference underflow on node[%p]", static_cast<const void*>(node));
}

struct str_container_impl : InternPool<str_value>
{
    static u32 hash(const std::string_view text) { return static_cast<u32>(xr_hash_string(text)); }
    static bool intact(const str_value& value)
    {
        return value.dwLength == xr_strlen(value.value()) && hash({ value.value(), value.dwLength }) == value.dwHash;
    }
};

str_container::str_container() : impl(xr_new<str_container_impl>()) {}

str_value* str_container::dock(const std::string_view text) const
{
    VERIFY(text.size() < std::numeric_limits<u32>::max());
    return impl->dock(str_container_impl::hash(text), text.data(), static_cast<u32>(text.size()), 1);
}

str_value* str_container::find(const std::string_view text) const
{
    return impl->find(str_container_impl::hash(text), text.data(), static_cast<u32>(text.size()));
}

void str_container::clean() const
{
    // -str_debug: a sweep right before recycling proves whether pooled strings were written over in place.
    if (g_shared_str_debug)
        verify();

    const auto [freed, alive] = impl->clean();
    if (g_shared_str_debug)
        Msg("* [x-ray]: str_debug: clean freed[%zu] nodes, alive[%zu]", freed, alive);
}

void str_container::verify() const
{
    Msg("strings verify started");
    impl->for_each([](const str_value& value)
    {
        R_ASSERT3(str_container_impl::intact(value), "CorePanic: read-only memory corruption (shared_strings)", value.value());
    });
    Msg("strings verify completed");
}

// Non-fatal: counts the strings somebody wrote over in place and names the first few, so a corruption report carries
// the evidence instead of a description.
size_t str_container::verify_report() const
{
    struct Stomped
    {
        u32 references, length;
        size_t found;
        char text[97];
    } first[5];
    size_t corrupted = 0;
    impl->for_each([&](const str_value& value)
    {
        if (str_container_impl::intact(value))
            return;
        if (corrupted < std::size(first))
        {
            Stomped& it = first[corrupted];
            it = { value.dwReference.load(std::memory_order_relaxed), value.dwLength, xr_strlen(value.value()) };
            std::snprintf(it.text, std::size(it.text), "%s", value.value());
        }
        ++corrupted;
    });
    for (const Stomped& it : std::span(first, std::min(corrupted, std::size(first))))
        Msg("! shared string stomped: ref[%u] len[%u/%zu] : %s", it.references, it.length, it.found, it.text);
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

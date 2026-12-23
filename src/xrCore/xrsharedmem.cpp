#include "stdafx.h"
#pragma hdrstop // huh?

#include "xrsharedmem.h"

#include "InternPool.h"

smem_container* g_pSharedMemoryContainer = nullptr;

struct smem_container_impl : InternPool<smem_value>
{
};

smem_container::smem_container() : impl(xr_new<smem_container_impl>()) {}

smem_container::~smem_container()
{
    clean();
    xr_delete(impl);
}

smem_value* smem_container::dock(u32 hash, u32 length, const void* bytes)
{
    VERIFY(hash && length && bytes);
    return impl->dock(hash, bytes, length, 0);
}

void smem_container::clean() { impl->clean(); }

size_t smem_container::stat_economy() const
{
    ptrdiff_t saved = 0;
    impl->for_each([&](const smem_value& value)
    {
        const ptrdiff_t references = value.dwReference.load(std::memory_order_relaxed);
        saved += (references - 1) * ptrdiff_t(value.dwLength) - ptrdiff_t(sizeof(smem_value));
    });
    return size_t(saved / ptrdiff_t(1024));
}

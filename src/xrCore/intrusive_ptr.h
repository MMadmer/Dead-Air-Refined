////////////////////////////////////////////////////////////////////////////
//	Module 		: intrusive_ptr.h
//	Created 	: 30.07.2004
//  Modified 	: 8.11.2016 by Im-Dex
//	Author		: Dmitriy Iassenev
//	Description : Intrusive pointer template
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <atomic>

struct intrusive_base
{
    intrusive_base() noexcept : m_ref_count(0) {}

    template <typename T>
    void release(T* object) noexcept
    {
        try
        {
            xr_delete(object);
        }
        catch (...) { }
    }

    void acquire() noexcept { m_ref_count.fetch_add(1, std::memory_order_relaxed); }

    bool release() noexcept { return m_ref_count.fetch_sub(1, std::memory_order_acq_rel) == 1; }

    bool released() const noexcept { return m_ref_count.load(std::memory_order_acquire) == 0; }

private:
    // Holders live on several threads (render workers via dsgraph, Lua finalizers on task workers),
    // so the bare increment was the same corruption class as the shared_str pool. Keep size_t width.
    std::atomic<size_t> m_ref_count;
};

template <typename ObjectType, typename BaseType = intrusive_base>
class intrusive_ptr
{
    using object_type = ObjectType;
    using base_type = BaseType;
    using self_type = intrusive_ptr<object_type, base_type>;

    static_assert(std::is_base_of_v<BaseType, ObjectType>,
        "ObjectType must be derived from the BaseType");

    object_type* m_object;

protected:
    void dec() noexcept
    {
        if (!m_object)
            return;

        if (m_object->release())
            m_object->release(m_object);
    }

public:
    intrusive_ptr() noexcept : m_object(nullptr) {}

    intrusive_ptr(object_type* rhs) noexcept : m_object(rhs)
    {
        if (m_object != nullptr)
            m_object->acquire();
    }

    intrusive_ptr(const self_type& rhs) noexcept : m_object(rhs.m_object)
    {
        if (m_object != nullptr)
            m_object->acquire();
    }

    intrusive_ptr(self_type&& rhs) noexcept : m_object(rhs.m_object) { rhs.m_object = nullptr; }

    ~intrusive_ptr() noexcept { dec(); }

    self_type& operator=(object_type* rhs) noexcept
    {
        dec();
        m_object = rhs;
        if (m_object != nullptr)
            m_object->acquire();

        return *this;
    }

    self_type& operator=(const self_type& rhs) noexcept
    {
        dec();
        m_object = rhs.m_object;
        if (m_object != nullptr)
            m_object->acquire();

        return *this;
    }

    self_type& operator=(self_type&& rhs) noexcept
    {
        dec();
        m_object = rhs.m_object;
        if (m_object != nullptr)
            rhs.m_object = nullptr;
        return *this;
    }

    object_type& operator*() const noexcept
    {
        VERIFY(m_object);
        return *m_object;
    }

    object_type* operator->() const noexcept
    {
        VERIFY(m_object);
        return m_object;
    }

    explicit operator bool() const noexcept { return m_object != nullptr; }

    bool operator==(const self_type& rhs) const noexcept { return m_object == rhs.m_object; }

    bool operator!=(const self_type& rhs) const noexcept { return m_object != rhs.m_object; }

    bool operator<(const self_type& rhs) const noexcept { return m_object < rhs.m_object; }

    bool operator>(const self_type& rhs) const noexcept { return m_object > rhs.m_object; }

    void swap(self_type& rhs) noexcept
    {
        object_type* tmp = m_object;
        m_object = rhs.m_object;
        rhs.m_object = tmp;
    }

    const object_type* get() const noexcept { return m_object; }
};

template <typename object_type, typename base_type>
void swap(intrusive_ptr<object_type, base_type>& lhs,
          intrusive_ptr<object_type, base_type>& rhs) noexcept
{
    lhs.swap(rhs);
}

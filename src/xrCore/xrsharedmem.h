#pragma once
#ifndef xrsharedmemH
#define xrsharedmemH

#include "Common/Noncopyable.hpp"

#include <atomic>
#include <utility>

//////////////////////////////////////////////////////////////////////////
struct alignas(16) smem_value
{
    std::atomic<u32> dwReference;
    u32 dwHash;
    u32 dwLength; // of the bytes
    smem_value* next;

    // The bytes lie behind it.
    [[nodiscard]] u8* value() noexcept { return reinterpret_cast<u8*>(this + 1); }
    [[nodiscard]] const u8* value() const noexcept { return reinterpret_cast<const u8*>(this + 1); }
};

struct smem_container_impl;
//////////////////////////////////////////////////////////////////////////
class smem_container : Noncopyable
{
public:
    smem_container();
    ~smem_container();

    // The block with a reference taken for the caller.
    smem_value* dock(u32 hash, u32 length, const void* bytes);
    void clean();

    // Kilobytes that sharing saves, the pool's own cost taken off.
    [[nodiscard]]
    size_t stat_economy() const;

private:
    smem_container_impl* impl;
};
extern smem_container* g_pSharedMemoryContainer;

//////////////////////////////////////////////////////////////////////////
template <class T>
class ref_smem
{
private:
    smem_value* p_{};

    void _dec() noexcept
    {
        if (smem_value* const v = std::exchange(p_, nullptr))
            v->dwReference.fetch_sub(1, std::memory_order_acq_rel);
    }

public:
    void _set(ref_smem const& rhs) noexcept
    {
        smem_value* v = rhs.p_;
        if (v)
            v->dwReference.fetch_add(1, std::memory_order_relaxed);
        _dec();
        p_ = v;
    }

    [[nodiscard]]
    const smem_value* _get() const { return p_; }
public:
    // construction
    ref_smem() = default;
    ref_smem(ref_smem const& rhs) noexcept { _set(rhs); }
    ref_smem(ref_smem&& rhs) noexcept : p_(std::exchange(rhs.p_, nullptr)) {}
    ~ref_smem() { _dec(); }
    void create(u32 dwCRC, u32 dwLength, const T* ptr)
    {
        smem_value* v = g_pSharedMemoryContainer->dock(dwCRC, dwLength * sizeof(T), ptr);
        _dec();
        p_ = v;
    }

    // assignment & accessors
    ref_smem& operator=(ref_smem const& rhs) noexcept
    {
        _set(rhs);
        return *this;
    }
    ref_smem& operator=(ref_smem&& rhs) noexcept
    {
        smem_value* const taken = std::exchange(rhs.p_, nullptr);
        _dec();
        p_ = taken;
        return *this;
    }
    T* operator*() const { return p_ ? (T*)p_->value() : 0; }
    bool operator!() const { return p_ == nullptr; }
    T& operator[](size_t id) { return ((T*)(p_->value()))[id]; }
    const T& operator[](size_t id) const { return ((T*)(p_->value()))[id]; }

    // misc func
    [[nodiscard]]
    u32 size() const
    {
        if (!p_)
            return 0;

        return p_->dwLength / sizeof(T);
    }

    void swap(ref_smem<T>& rhs) noexcept { std::swap(p_, rhs.p_); }
    bool equal(ref_smem<T>& rhs) { return p_ == rhs.p_; }

    [[nodiscard]]
    u32 ref_count() const { return p_ ? p_->dwReference.load(std::memory_order_relaxed) : 0; }
};

// res_ptr == res_ptr
// res_ptr != res_ptr
// const res_ptr == ptr
// const res_ptr != ptr
// ptr == const res_ptr
// ptr != const res_ptr
// res_ptr < res_ptr
// res_ptr > res_ptr
// XXX: Make these comparison operators complete (if they are even required). Missing <= and >=.
template <class T>
IC bool operator==(ref_smem<T> const& a, ref_smem<T> const& b)
{
    return a._get() == b._get();
}
template <class T>
IC bool operator!=(ref_smem<T> const& a, ref_smem<T> const& b)
{
    return !(a==b);
}
template <class T>
IC bool operator<(ref_smem<T> const& a, ref_smem<T> const& b)
{
    return a._get() < b._get();
}
template <class T>
IC bool operator>(ref_smem<T> const& a, ref_smem<T> const& b)
{
    return a._get() > b._get();
}

// externally visible standard functionality
template <class T>
IC void swap(ref_smem<T>& lhs, ref_smem<T>& rhs)
{
    lhs.swap(rhs);
}

#endif

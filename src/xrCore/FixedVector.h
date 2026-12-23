#pragma once
#include "xrCore/xr_types.h"
#include "xrCore/xrDebug_macros.h"

#include <algorithm>

void report_full_list(size_t wanted, size_t capacity);

// A list in place, of at most `dim` elements. Lengths come from files and configurations: what does not fit is left out
// and said in the log.
template <class T, size_t dim>
class svector
{
public:
    using size_type = size_t;
    using value_type = T;
    using iterator = value_type*;
    using const_iterator = const value_type*;
    using reference = value_type&;
    using const_reference = const value_type&;

private:
    value_type array[dim];
    u32 count;

    static u32 fitting(size_t wanted)
    {
        if (wanted <= dim) [[likely]]
            return u32(wanted);
        report_full_list(wanted, dim);
        return u32(dim);
    }

public:
    svector() : count(0) {}
    svector(iterator p, size_t c) { assign(p, c); }
    IC iterator begin() { return array; }
    IC iterator end() { return array + count; }
    IC const_iterator begin() const { return array; }
    IC const_iterator end() const { return array + count; }
    IC const_iterator cbegin() const { return array; }
    IC const_iterator cend() const { return array + count; }
    IC u32 size() const { return count; }
    IC void clear() { count = 0; }

    IC void resize(size_t c)
    {
        count = fitting(c);
    }

    IC void reserve(size_t c) {}

    IC void push_back(value_type e)
    {
        if (count < dim) [[likely]]
            array[count++] = e;
        else
            report_full_list(count + size_t(1), dim);
    }

    IC void pop_back()
    {
        VERIFY(count);
        count--;
    }

    IC reference operator[](u32 id)
    {
        VERIFY(id < count);
        return array[id];
    }

    IC const_reference operator[](u32 id) const
    {
        VERIFY(id < count);
        return array[id];
    }

    IC reference front() { return array[0]; }
    IC reference back() { return array[count - 1]; }

    IC reference last()
    {
        VERIFY(count < dim);
        return array[count];
    }

    IC const_reference front() const { return array[0]; }
    IC const_reference back() const { return array[count - 1]; }
    IC const_reference last() const
    {
        VERIFY(count < dim);
        return array[count];
    }

    IC void inc() { count++; }
    IC bool empty() const { return 0 == count; }
    IC void erase(u32 id)
    {
        VERIFY(id < count);
        count--;
        for (u32 i = id; i < count; i++)
            array[i] = array[i + 1];
    }

    IC void erase(iterator it) { erase(u32(it - begin())); }
    IC void insert(u32 id, reference V)
    {
        VERIFY(id <= count);
        const u32 longer = fitting(count + size_t(1));
        if (longer == count)
            return;
        std::move_backward(array + id, array + count, array + longer);
        array[id] = V;
        count = longer;
    }
    IC void assign(const_iterator p, size_t c)
    {
        count = fitting(c);
        std::copy_n(p, count, array);
    }
    IC bool equal(const svector<value_type, dim>& base) const
    {
        if (size() != base.size())
            return false;
        for (u32 cmp = 0; cmp < size(); cmp++)
            if ((*this)[cmp] != base[cmp])
                return false;
        return true;
    }
};

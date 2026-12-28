#pragma once
#ifndef __FRECT
#define __FRECT
#include "_vector2.h"

template <class T>
struct _rect
{
public:
    using TYPE = T;
    using Self = _rect<T>;
    using SelfRef = Self&;
    using SelfCRef = const Self&;
    using Tvector = _vector2<T>;

public:
    Tvector lt;
    Tvector rb;

    IC SelfRef set(const T _x1, const T _y1, const T _x2, const T _y2)
    {
        lt.x = _x1;
        lt.y = _y1;
        rb.x = _x2;
        rb.y = _y2;
        return *this;
    };
    IC SelfRef set(const Tvector& mn, const Tvector& mx)
    {
        lt.x = mn.x;
        lt.y = mn.y;
        rb.x = mx.x;
        rb.y = mx.y;
        return *this;
    };
    IC SelfRef set(const Self& r)
    {
        lt.x = r.lt.x;
        lt.y = r.lt.y;
        rb.x = r.rb.x;
        rb.y = r.rb.y;
        return *this;
    };
    IC SelfRef set_zero()
    {
        lt.x = T(0);
        lt.y = T(0);
        rb.x = T(0);
        rb.y = T(0);
        return *this;
    };

    IC SelfRef invalidate()
    {
        lt.x = type_max<T>;
        lt.y = type_max<T>;
        rb.x = type_min<T>;
        rb.y = type_min<T>;
        return *this;
    };
    IC bool valide() { return lt.x < rb.x && lt.y < rb.y; }
    IC SelfRef set_empty() { return invalidate(); }
    IC bool is_empty() { return !valide(); }
    IC SelfRef add(T x, T y)
    {
        lt.x += x;
        lt.y += y;
        rb.x += x;
        rb.y += y;
        return *this;
    };
    IC SelfRef sub(T x, T y)
    {
        lt.x -= x;
        lt.y -= y;
        rb.x -= x;
        rb.y -= y;
        return *this;
    };
    IC SelfRef mul(T x, T y)
    {
        lt.x *= x;
        lt.y *= y;
        rb.x *= x;
        rb.y *= y;
        return *this;
    };
    IC SelfRef div(T x, T y)
    {
        lt.x /= x;
        lt.y /= y;
        rb.x /= x;
        rb.y /= y;
        return *this;
    };

    IC SelfRef add(const Self& r, T x, T y)
    {
        lt.x = r.lt.x + x;
        lt.y = r.lt.y + y;
        rb.x = r.rb.x + x;
        rb.y = r.rb.y + y;
        return *this;
    };
    IC SelfRef sub(const Self& r, T x, T y)
    {
        lt.x = r.lt.x - x;
        lt.y = r.lt.y - y;
        rb.x = r.rb.x - x;
        rb.y = r.rb.y - y;
        return *this;
    };
    IC SelfRef mul(const Self& r, T x, T y)
    {
        lt.x = r.lt.x * x;
        lt.y = r.lt.y * y;
        rb.x = r.rb.x * x;
        rb.y = r.rb.y * y;
        return *this;
    };
    IC SelfRef div(const Self& r, T x, T y)
    {
        lt.x = r.lt.x / x;
        lt.y = r.lt.y / y;
        rb.x = r.rb.x / x;
        rb.y = r.rb.y / y;
        return *this;
    };

    IC BOOL in(T x, T y) const { return (x >= lt.x) && (x <= rb.x) && (y >= lt.y) && (y <= rb.y); };
    IC BOOL in(const Tvector& p) const { return (p.x >= lt.x) && (p.x <= rb.x) && (p.y >= lt.y) && (p.y <= rb.y); };
    IC BOOL cmp(_rect<int>& r) { return lt.x == r.lt.x && lt.y == r.lt.y && rb.x == r.rb.x && rb.y == r.rb.y; };
    IC BOOL cmp(_rect<float>& r)
    {
        return fsimilar(lt.x, r.lt.x) && fsimilar(lt.y, r.lt.y) && fsimilar(rb.x, r.rb.x) && fsimilar(rb.y, r.rb.y);
    };

    IC void getcenter(Tvector& center) const
    {
        center.add(rb, lt);
        center.div(2);
    }
    IC void getsize(Tvector& sz) const { sz.sub(rb, lt); }
    IC T width() const { return rb.x - lt.x; }
    IC T height() const { return rb.y - lt.y; }
    IC SelfRef shrink(T x, T y)
    {
        lt.x += x;
        lt.y += y;
        rb.x -= x;
        rb.y -= y;
        return *this;
    };
    IC SelfRef grow(T x, T y)
    {
        lt.x -= x;
        lt.y -= y;
        rb.x += x;
        rb.y += y;
        return *this;
    };

    IC BOOL intersected(SelfCRef b1, SelfCRef b2) const
    {
        return !(b1.lt.x > b2.rb.x || b1.rb.x < b2.lt.x || b1.lt.y > b2.rb.y || b1.rb.y < b2.lt.y);
    }
    IC BOOL intersected(SelfCRef b) const { return intersected(*this, b); }
    IC BOOL intersection(SelfCRef b1, SelfCRef b2)
    {
        if (!intersected(b1, b2))
            return (false);

        lt.x = std::max(b1.lt.x, b2.lt.x);
        lt.y = std::max(b1.lt.y, b2.lt.y);
        rb.x = std::min(b1.rb.x, b2.rb.x);
        rb.y = std::min(b1.rb.y, b2.rb.y);
        return (true);
    }
};

using Frect = _rect<float>;
using Irect = _rect<int>;

template <class T>
bool _valid(const _rect<T>& m)
{
    return m.lt._valid() && m.rb._valid();
}

#endif

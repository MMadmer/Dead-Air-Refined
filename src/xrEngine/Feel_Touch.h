#pragma once

#include "ObjectRef.h"
#include "xrCommon/xr_vector.h"

// fwd. decl.
class IGameObject;
template <class T> struct _vector3;
using Fvector = _vector3<float>;

namespace Feel
{
// The objects in touch, in the order they came. One that is destroyed is out of touch before it is freed.
class Touched
{
    xr_vector<IGameObject*> m_objects;
    xr_vector<ObjectWatch> m_watches; // of the objects at the same places

    void erase(const size_t place)
    {
        m_objects.erase(m_objects.begin() + place);
        m_watches.erase(m_watches.begin() + place);
    }

public:
    // The reaction is told of an object that goes while it is in touch.
    void add(IGameObject* object, ObjectHandle handle, const ObjectWatch::Reaction& gone);
    // Whether it was in touch.
    bool remove(const IGameObject* object);
    void clear();

    // Takes out every object that does not stay, and says so once it is out.
    template <typename Stays, typename Left>
    void sweep(const Stays& stays, const Left& left)
    {
        for (size_t place = 0; place < m_objects.size();)
        {
            IGameObject* object = m_objects[place];
            if (stays(object))
            {
                ++place;
                continue;
            }
            erase(place);
            left(object);
        }
    }

    [[nodiscard]] auto begin() const { return m_objects.begin(); }
    [[nodiscard]] auto end() const { return m_objects.end(); }
    [[nodiscard]] size_t size() const { return m_objects.size(); }
    [[nodiscard]] bool empty() const { return m_objects.empty(); }
    [[nodiscard]] IGameObject* operator[](const size_t place) const { return m_objects[place]; }
};

class Touch
{
public:
    struct DenyTouch
    {
        ObjectRef<IGameObject> O;
        u32 Expire;
    };

protected:
    xr_vector<DenyTouch> feel_touch_disable;

public:
    Touched feel_touch;
    xr_vector<IGameObject*> q_nearest;

private:
    void feel_touch_gone(IGameObject* O);

public:
    virtual ~Touch() = default;

    virtual bool feel_touch_contact(IGameObject* O);
    virtual void feel_touch_update(Fvector& P, float R);
    virtual void feel_touch_deny(IGameObject* O, u32 T);
    virtual void feel_touch_new(IGameObject* O){};
    // Called once for each that came, also for one that is about to be destroyed: it is whole still.
    virtual void feel_touch_delete(IGameObject* O){};
    // Everything is out of touch, and feel_touch_delete is not called.
    void feel_touch_clear() { feel_touch.clear(); }
};
};

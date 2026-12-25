////////////////////////////////////////////////////////////////////////////
//	Module 		: object_manager.h
//	Created 	: 30.12.2003
//  Modified 	: 30.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Object manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/ObjectRef.h"

template <typename T>
class CObjectManager
{
public:
    using OBJECTS = xr_vector<ObjectRef<T>>;

protected:
    OBJECTS m_objects;
    ObjectRef<T> m_selected;

public:
    CObjectManager();
    virtual ~CObjectManager();
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual void update();
    bool add(T* object);
    virtual bool is_useful(T* object) const;
    virtual float do_evaluate(T* object) const;
    virtual void reset();

public:
    IC T* selected() const;
    IC const OBJECTS& objects() const;
};

#include "base/object_manager_inline.h"

#pragma once

#include "PHReqComparer.h"
#include "PHCommander.h"

#include "xrEngine/xr_object.h"

#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_callback_ex.h"

class XRPHYSICS_API CPHScriptCondition : public CPHCondition, public CPHReqComparerV
{
    luabind::functor<bool>* m_lua_function;

    CPHScriptCondition(const CPHScriptCondition& func);

public:
    CPHScriptCondition(const luabind::functor<bool>& func);
    ~CPHScriptCondition() override;
    bool is_true() override;
    bool obsolete() const override;
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptCondition* v) const override
    {
        const auto& lhs = static_cast<const luabind::adl::object&>(*m_lua_function);
        const auto& rhs = static_cast<const luabind::adl::object&>(*v->m_lua_function);
        return lhs == rhs;
    }
};

class XRPHYSICS_API CPHScriptAction : public CPHAction, public CPHReqComparerV
{
    bool b_obsolete;
    luabind::functor<void>* m_lua_function;

public:
    CPHScriptAction(const luabind::functor<void>& func);
    CPHScriptAction(const CPHScriptAction& action);
    ~CPHScriptAction() override;
    void run() override;
    bool obsolete() const override;
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptAction* v) const override
    {
        const auto& lhs = static_cast<const luabind::adl::object&>(*m_lua_function);
        const auto& rhs = static_cast<const luabind::adl::object&>(*v->m_lua_function);
        return lhs == rhs;
    }
};

class XRPHYSICS_API CPHScriptObjectCondition : public CPHCondition, public CPHReqComparerV
{
    luabind::object* m_lua_object;
    shared_str m_method_name;

public:
    CPHScriptObjectCondition(const luabind::object& lua_object, LPCSTR method);
    CPHScriptObjectCondition(const CPHScriptObjectCondition& object);
    ~CPHScriptObjectCondition() override;
    bool is_true() override;
    bool obsolete() const override;
    virtual bool compare(const luabind::object* v) const { return *m_lua_object == *v; }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptObjectCondition* v) const override;
};

class XRPHYSICS_API CPHScriptObjectAction : public CPHAction, public CPHReqComparerV
{
    bool b_obsolete;
    luabind::object* m_lua_object;
    shared_str m_method_name;

public:
    CPHScriptObjectAction(const luabind::object& lua_object, LPCSTR method);
    CPHScriptObjectAction(const CPHScriptObjectAction& object);
    ~CPHScriptObjectAction() override;
    void run() override;
    bool obsolete() const override;
    virtual bool compare(const luabind::object* v) const { return *m_lua_object == *v; }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptObjectAction* v) const override;
};
//////////////////////////////////////////////////////////////////////////////////////////

class XRPHYSICS_API CPHScriptObjectConditionN : public CPHCondition, public CPHReqComparerV
{
    CScriptCallbackEx<bool> m_callback;

public:
    CPHScriptObjectConditionN(const luabind::object& object, const luabind::functor<bool>& functor);
    ~CPHScriptObjectConditionN() override;
    bool is_true() override;
    bool obsolete() const override;
    virtual bool compare(const luabind::object* v) const { return m_callback == (*v); }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptObjectConditionN* v) const override { return m_callback == v->m_callback; }
};

class XRPHYSICS_API CPHScriptObjectActionN : public CPHAction, public CPHReqComparerV
{
    bool b_obsolete;
    CScriptCallbackEx<void> m_callback;

public:
    CPHScriptObjectActionN(const luabind::object& object, const luabind::functor<void>& functor);
    ~CPHScriptObjectActionN() override;
    void run() override;
    bool obsolete() const override;
    virtual bool compare(const luabind::object* v) const { return m_callback == *v; }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPHScriptObjectActionN* v) const override { return m_callback == v->m_callback; }
};

class CPHScriptGameObjectCondition : public CPHScriptObjectConditionN
{
    IGameObject* m_obj;
    bool b_obsolete;

public:
    CPHScriptGameObjectCondition(
        const luabind::object& object, const luabind::functor<bool>& functor, IGameObject* gobj)
        : CPHScriptObjectConditionN(object, functor)
    {
        m_obj = gobj;
        b_obsolete = false;
    }
    bool is_true() override
    {
        b_obsolete = CPHScriptObjectConditionN::is_true();
        return b_obsolete;
    }
    virtual bool compare(const IGameObject* v) const { return m_obj->ID() == v->ID(); }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool obsolete() const override { return b_obsolete; }
};

class CPHScriptGameObjectAction : public CPHScriptObjectActionN
{
    IGameObject* m_obj;

public:
    CPHScriptGameObjectAction(const luabind::object& object, const luabind::functor<void>& functor, IGameObject* gobj)
        : CPHScriptObjectActionN(object, functor)
    {
        m_obj = gobj;
    }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    virtual bool compare(const IGameObject* v) const { return m_obj->ID() == v->ID(); }
};

class CPHSriptReqObjComparer : public CPHReqComparerV
{
    luabind::object* m_lua_object;

public:
    CPHSriptReqObjComparer(const luabind::object& lua_object) { m_lua_object = xr_new<luabind::object>(lua_object); }
    CPHSriptReqObjComparer(const CPHSriptReqObjComparer& object)
    {
        m_lua_object = xr_new<luabind::object>(*object.m_lua_object);
    }
    virtual ~CPHSriptReqObjComparer() { xr_delete(m_lua_object); }
    bool compare(const CPHScriptObjectCondition* v) const override { return v->compare(m_lua_object); }
    bool compare(const CPHScriptObjectAction* v) const override { return v->compare(m_lua_object); }
    bool compare(const CPHScriptObjectConditionN* v) const override { return v->compare(m_lua_object); }
    bool compare(const CPHScriptObjectActionN* v) const override { return v->compare(m_lua_object); }
};

class CPHSriptReqGObjComparer : public CPHReqComparerV
{
    IGameObject* m_object;

public:
    CPHSriptReqGObjComparer(IGameObject* object) { m_object = object; }
    bool compare(const CPHScriptGameObjectAction* v) const override { return v->compare(m_object); }
    bool compare(const CPHScriptGameObjectCondition* v) const override { return v->compare(m_object); }
};

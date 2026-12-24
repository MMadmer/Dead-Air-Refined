#pragma once

#include "PHReqComparer.h"
#include "PHCommander.h"

#include "xrEngine/xr_object.h"

#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_callback_ex.h"

class CPHScriptCondition : public CPHCondition, public CPHReqComparerV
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

class CPHScriptAction : public CPHAction, public CPHReqComparerV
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

class CPHScriptObjectCondition : public CPHCondition, public CPHReqComparerV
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

class CPHScriptObjectAction : public CPHAction, public CPHReqComparerV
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

class CPHScriptObjectConditionN : public CPHCondition, public CPHReqComparerV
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

class CPHScriptObjectActionN : public CPHAction, public CPHReqComparerV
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
    u16 m_object_id;
    bool b_obsolete;

public:
    CPHScriptGameObjectCondition(
        const luabind::object& object, const luabind::functor<bool>& functor, IGameObject* gobj)
        : CPHScriptObjectConditionN(object, functor)
    {
        m_object_id = gobj->ID();
        b_obsolete = false;
    }
    bool is_true() override
    {
        b_obsolete = CPHScriptObjectConditionN::is_true();
        return b_obsolete;
    }
    virtual bool compare(const u16 object_id) const { return m_object_id == object_id; }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool obsolete() const override { return b_obsolete; }
};

class CPHScriptGameObjectAction : public CPHScriptObjectActionN
{
    u16 m_object_id;

public:
    CPHScriptGameObjectAction(const luabind::object& object, const luabind::functor<void>& functor, IGameObject* gobj)
        : CPHScriptObjectActionN(object, functor)
    {
        m_object_id = gobj->ID();
    }
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    virtual bool compare(const u16 object_id) const { return m_object_id == object_id; }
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
    u16 m_object_id;

public:
    CPHSriptReqGObjComparer(IGameObject* object) { m_object_id = object->ID(); }
    bool compare(const CPHScriptGameObjectAction* v) const override { return v->compare(m_object_id); }
    bool compare(const CPHScriptGameObjectCondition* v) const override { return v->compare(m_object_id); }
};

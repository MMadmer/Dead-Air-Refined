#pragma once

#include "alife/GameTaskDefs.h"
#include "alife/map_location.h"
#include "base/task_definitions.h"

// XXX: include "xrScriptEngine/script_space_forward.hpp" into Functor.hpp, define functor
#include "xrCommon/xr_deque.h"
#include "xrScriptEngine/Functor.hpp"
#include "base/alife_space.h"

class CGameTaskManager;
class CGameTask;

// A deque: the function that is being called stays where it is while it adds another one.
using task_state_functors = xr_deque<luabind::functor<bool>>;

class SGameTaskObjective
{
    friend class CGameTask;
    friend class CGameTaskManager;

protected:
    CGameTask* m_parent{};
    ETaskState m_task_state{eTaskStateDummy};
    ETaskType m_task_type{eTaskTypeDummy};

public:
    virtual ~SGameTaskObjective() = default;

    TASK_OBJECTIVE_ID m_idx;
    shared_str m_Title;
    shared_str m_Description;

    shared_str m_article_id; // of the encyclopedia
    shared_str m_icon_texture_name;

    // PDA visibility. A hidden objective takes no row in the task list at all - it is
    // still tracked and can still be completed, it is simply not shown. Only scripts set
    // it; tasks declared in game_tasks.xml never hide a step.
    bool m_hidden{};

    // map
    shared_str m_map_hint;
    shared_str m_map_location;
    u16 m_map_object_id{};
    bool m_def_location_enabled{};
    MapLocationId m_linked_map_location;

    // timing
    ALife::_TIME_ID m_ReceiveTime{};
    ALife::_TIME_ID m_FinishTime{};
    ALife::_TIME_ID m_TimeToComplete{};
    ALife::_TIME_ID m_timer_finish{};

private:
    TaskEnds m_infos;
    TaskEnds m_function_names;

    // The functions of these names, in the same order: FindFunctions, and AddFunction for one more.
    task_state_functors m_complete_functions;
    task_state_functors m_fail_functions;
    task_state_functors m_on_complete_functions;
    task_state_functors m_on_fail_functions;

    void Load(const ObjectiveDefinition& definition);

public:
    SGameTaskObjective(CGameTask* parent, TASK_OBJECTIVE_ID idx) : m_parent(parent), m_idx(idx) {}

    CGameTask* GetParent() const { return m_parent; }

    void SetTaskState(ETaskState state);
    auto GetTaskState() const { return m_task_state; }

    auto GetTaskType() const { return m_task_type; }
    virtual MapLocationId LinkedMapLocation() { return m_linked_map_location; }

    ETaskState UpdateState();

private:
    void SendInfo(const xr_vector<shared_str>&);
    bool CheckInfo(const xr_vector<shared_str>&) const;
    void AddFunction(xr_vector<shared_str>& names, task_state_functors& functions, pcstr name);
    void CallAllFuncs(const task_state_functors& v);
    bool CheckFunctions(const task_state_functors& v) const;

protected:
    virtual void ChangeStateCallback();

public:
    void RemoveMapLocations(bool notify);
    void ChangeMapLocation(pcstr new_map_location, u16 new_map_object_id);
    void CreateMapLocation(bool on_load); // Made public only for Lua export

    // for scripting access
    auto GetType_script() const { return m_task_type; }
    void SetType_script(int t)  { m_task_type = (ETaskType)t; }

    auto GetID() const { return m_idx; }

    bool IsVisible_script() const { return !m_hidden; }
    void SetVisible_script(bool visible) { m_hidden = !visible; }

    auto GetTitle_script() const { return m_Title.c_str(); }
    void SetTitle_script(pcstr title) { m_Title = title; }

    auto GetDescription_script() const { return m_Description.c_str(); }
    void SetDescription_script(pcstr desc) { m_Description = desc; }

    // encyclopedia
    void SetArticleID_script(cpcstr id) { m_article_id = id; }
    void SetArticleKey_script(cpcstr) {} // nothing asks for it

    // icon
    auto GetIconName_script() const { return m_icon_texture_name.c_str(); }
    void SetIconName_script(pcstr tex) { m_icon_texture_name = tex; }

    // map
    void SetMapHint_script(pcstr hint) { m_map_hint = hint; }
    void SetMapLocation_script(pcstr mls) { m_map_location = mls; }
    void SetMapObjectID_script(int id) { m_map_object_id = (u16)id; }

    // callbacks and infos
    void AddCompleteInfo_script(pcstr str);
    void AddCompleteFunc_script(pcstr str);

    void AddOnCompleteInfo_script(pcstr str);
    void AddOnCompleteFunc_script(pcstr str);

    void AddFailInfo_script(pcstr str);
    void AddFailFunc_script(pcstr str);

    void AddOnFailInfo_script(pcstr str);
    void AddOnFailFunc_script(pcstr str);

    // Looks the functions up by their names.
    void FindFunctions();
};

using OBJECTIVES_VECTOR = xr_vector<SGameTaskObjective>;

class CGameTask final : public SGameTaskObjective, public Noncopyable
{
public:
    TASK_ID m_ID;
    u32 m_priority{};
    bool m_read{};

private:
    OBJECTIVES_VECTOR m_Objectives;
    TASK_OBJECTIVE_ID m_active_objective{ ROOT_TASK_OBJECTIVE };

public:
    CGameTask() : SGameTaskObjective(this, ROOT_TASK_OBJECTIVE) {}
    explicit CGameTask(const TaskDefinition& definition) : CGameTask() { Load(definition); }

    void Load(const TaskDefinition& definition);

    // A save keeps the task itself, neither its steps nor its infos.
    void save(IWriter& stream);
    void load(IReader& stream);

    void ChangeStateCallback() override;

    TASK_OBJECTIVE_ID ActiveObjectiveIdx() const;
    SGameTaskObjective& Objective(TASK_OBJECTIVE_ID idx);
    const SGameTaskObjective& Objective(TASK_OBJECTIVE_ID idx) const;
    ETaskState ObjectiveState(TASK_OBJECTIVE_ID idx) const;
    void SetActiveObjective(TASK_OBJECTIVE_ID idx);
    TASK_OBJECTIVE_ID GetObjectivesCount(bool without_root = false) const;

    using SGameTaskObjective::SetTaskState;
    void SetTaskState(ETaskState state, TASK_OBJECTIVE_ID objective_id);
    bool HasObjectiveInProgress() const;

    // map
    void OnArrived();
    MapLocationId LinkedMapLocation() override;
    bool HasMark(MapLocationId mark) const; // of its own or of one of its steps

    void FillEncyclopedia() const;

    // for scripting access
    void Load_script(pcstr id);

    auto GetID_script() const { return m_ID.c_str(); }
    void SetID_script(pcstr id) { m_ID = id; }

    auto GetPriority_script() const { return m_priority; }
    void SetPriority_script(int prio) { m_priority = prio; }

    void AddObjective_script(SGameTaskObjective* O);
    SGameTaskObjective* GetObjective_script(TASK_OBJECTIVE_ID objective_id);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

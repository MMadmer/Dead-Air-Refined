#include "pch_script.h"
#include "level/GameTask.h"
#include "level/encyclopedia_article.h"
#include "level/map_manager.h"

#include "object/Level.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_callback_ex.h"
#include "base/ai_space.h"
#include "alife/alife_registry_wrappers.h"
#include "alife/alife_simulator.h"
#include "alife/alife_story_registry.h"
#include "level/GametaskManager.h"
#include "xrEngine/game_object_space.h"
#include "base/story_ids.h"
#include "Common/object_broker.h"
#include "alife/alife_registry_wrapper.h"
#include "alife/alife_simulator_base.h"
#include "base/definitions.h"
#include "alife/encyclopedia_article_defs.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "alife/map_location_list.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

namespace
{
// Where a task's spot is; u16(-1) while no such object is there.
u16 ObjectOfStory(const shared_str& name)
{
    const ALife::_STORY_ID id = story_id_of(name);
    if (id == INVALID_STORY_ID)
    {
        Msg("! A task names the story id [%s], which is not in game.ltx", name.c_str());
        return u16(-1);
    }

    if (ai().get_alife())
    {
        const CSE_ALifeDynamicObject* object = ai().alife().story_objects().object(id, true);
        return object ? object->ID : u16(-1);
    }

    const u32 count = Level().Objects.o_count();
    for (u32 i = 0; i < count; ++i)
    {
        const CGameObject* object = smart_cast<CGameObject*>(Level().Objects.o_get_by_iterator(i));
        if (object && object->story_id() == id)
            return object->ID();
    }
    return u16(-1);
}

void FindFunction(const shared_str& name, luabind::functor<bool>& function)
{
    if (!GEnv.ScriptEngine->functor(name.c_str(), function))
        Msg("! Cannot find script function described in task objective [%s]", name.size() ? name.c_str() : "");
}

// A script may make a task before it gives it, and where no level is up.
void TellTasksChanged()
{
    if (g_pGameLevel)
        Level().GameTaskManager().OnTasksChanged();
}
} // namespace

void SGameTaskObjective::Load(const ObjectiveDefinition& definition)
{
    m_Description = definition.text;
    if (definition.article.size())
        m_article_id = definition.article;

    m_map_location = definition.spot;
    m_map_hint = definition.spot_hint;
    m_def_location_enabled = !definition.spot_hidden;
    m_map_object_id = definition.story_object.size() ? ObjectOfStory(definition.story_object) : u16(-1);

    m_infos = definition.infos;
    m_function_names = definition.functions;
    FindFunctions();
}

void CGameTask::Load(const TaskDefinition& definition)
{
    m_ID = definition.id;
    m_Title = definition.title;
    m_icon_texture_name = definition.icon;
    m_priority = definition.priority;

    m_Objectives.clear();
    for (size_t i = 0; i < definition.objectives.size(); ++i)
    {
        SGameTaskObjective& objective =
            i == ROOT_TASK_OBJECTIVE ? *this : m_Objectives.emplace_back(this, TASK_OBJECTIVE_ID(i));
        objective.Load(definition.objectives[i]);
    }
}

void CGameTask::Load_script(pcstr id)
{
    m_ID = id;
    if (const TaskDefinition* definition = task_definitions().find(m_ID))
        Load(*definition);
    else
        Msg("! There is no task [%s] in gameplay\\game_tasks.xml", m_ID.size() ? m_ID.c_str() : "");
}

void SGameTaskObjective::SetTaskState(ETaskState state)
{
    m_task_state = state;
    TellTasksChanged();
    if ((m_task_state == eTaskStateFail) || (m_task_state == eTaskStateCompleted))
    {
        RemoveMapLocations(false);
        m_FinishTime = Level().GetGameTime();

        if (m_task_state == eTaskStateFail)
        {
            SendInfo(m_infos.on_fail);
            CallAllFuncs(m_on_fail_functions);
        }
        else
        {
            SendInfo(m_infos.on_complete);
            CallAllFuncs(m_on_complete_functions);
        }
    }
    ChangeStateCallback();
}

TASK_OBJECTIVE_ID CGameTask::ActiveObjectiveIdx() const
{
    return m_active_objective;
}

SGameTaskObjective& CGameTask::Objective(TASK_OBJECTIVE_ID idx)
{
    if (idx == ROOT_TASK_OBJECTIVE)
        return *this;
    return m_Objectives[idx - 1];
}

const SGameTaskObjective& CGameTask::Objective(TASK_OBJECTIVE_ID idx) const
{
    if (idx == ROOT_TASK_OBJECTIVE)
        return *this;
    return m_Objectives[idx - 1];
}

ETaskState CGameTask::ObjectiveState(TASK_OBJECTIVE_ID idx) const
{
    return Objective(idx).GetTaskState();
}

void CGameTask::SetActiveObjective(TASK_OBJECTIVE_ID idx)
{
    if (idx == ROOT_TASK_OBJECTIVE && !m_Objectives.empty())
        idx = 1;
    m_active_objective = idx;
}

TASK_OBJECTIVE_ID CGameTask::GetObjectivesCount(bool without_root /*= false*/) const
{
    const auto count = TASK_OBJECTIVE_ID(m_Objectives.size());
    return without_root ? count : TASK_OBJECTIVE_ID(count + 1); // plus task itself (root objective)
}

void CGameTask::SetTaskState(ETaskState state, TASK_OBJECTIVE_ID objective_id)
{
    Objective(objective_id).SetTaskState(state);

    // Set state for task and all sub-tasks
    if (objective_id == ROOT_TASK_OBJECTIVE)
    {
        for (SGameTaskObjective& objective : m_Objectives)
        {
            if (objective.GetTaskState() == eTaskStateInProgress)
                objective.SetTaskState(state);
        }
    }
}

bool CGameTask::HasObjectiveInProgress() const
{
    for (const SGameTaskObjective& objective : m_Objectives)
    {
        if (objective.GetTaskState() == eTaskStateInProgress)
            return true;
    }
    return false;
}

void CGameTask::OnArrived()
{
    SetActiveObjective(ROOT_TASK_OBJECTIVE);

    m_task_state = eTaskStateInProgress;
    if (m_task_type == eTaskTypeDummy)
        m_task_type = eTaskTypeStoryline;
    for (SGameTaskObjective& objective : m_Objectives)
    {
        objective.m_task_state = eTaskStateInProgress;
        if (objective.m_task_type == eTaskTypeDummy)
            objective.m_task_type = eTaskTypeStoryline;
        // a step that names its own target gets its own spot, or the map would show
        // where the task is and never where its current step is
        objective.CreateMapLocation(false);
    }

    m_read = false;

    FillEncyclopedia();
    CreateMapLocation(false);
}

void CGameTask::FillEncyclopedia() const
{
    ARTICLE_VECTOR& article_vector = Actor()->encyclopedia_registry->registry().objects();
    for (const SGameTaskObjective& obj : m_Objectives)
    {
        if (obj.m_article_id.size())
            learn_article(article_vector, obj.m_article_id);
    }
}

MapLocationId CGameTask::LinkedMapLocation()
{
    if (m_active_objective == ROOT_TASK_OBJECTIVE)
        return m_linked_map_location;

    return Objective(m_active_objective).LinkedMapLocation();
}

bool CGameTask::HasMark(const MapLocationId mark) const
{
    return m_linked_map_location == mark ||
        std::ranges::any_of(m_Objectives, [mark](const SGameTaskObjective& step) { return step.m_linked_map_location == mark; });
}

void SGameTaskObjective::CreateMapLocation(bool on_load)
{
    if (m_map_object_id == u16(-1) || m_map_location.size() == 0)
    {
        return;
    }

    CMapManager& maps = Level().MapManager();
    // A save keeps the marks of the steps without the steps: one that is made again takes its mark over.
    CMapLocation* location = !m_parent ? nullptr : maps.Locations().FindOf(m_map_object_id, [&](const CMapLocation& other) {
        return other.Type() == m_map_location && other.OwnerTask() == m_parent->m_ID && !m_parent->HasMark(other.Id());
    });
    if (!location && !on_load)
    {
        location = maps.Find(maps.AddMapLocation(m_map_location, m_map_object_id));
        if (location && m_parent)
            location->SetOwnerTask(m_parent->m_ID);
    }

    // On load the spot is looked up among the existing ones, not created, and a miss is an
    // ordinary outcome: the save simply has no marker for this objective. Drawing one here would
    // rewrite the saved game on the fly, so the objective goes without it.
    if (!location)
    {
        static u32 reported = 0;
        if (reported < 8)
        {
            ++reported;
            Msg("! Map location [%s] for object [%u] not found%s, the objective stays unmarked",
                m_map_location.c_str() ? m_map_location.c_str() : "", u32(m_map_object_id),
                on_load ? " on load" : "");
        }
        return;
    }

    if (!on_load)
    {
        if (m_map_hint.size())
        {
            location->SetHint(m_map_hint);
        }
        location->DisablePointer();
        location->SetSerializable(true);
    }

    location->SetTimerFinish(m_timer_finish);
    m_linked_map_location = location->Id();
}

void SGameTaskObjective::RemoveMapLocations(bool notify)
{
    if (m_linked_map_location && !notify)
        Level().MapManager().RemoveMapLocation(m_linked_map_location);

    m_map_location = nullptr;
    m_linked_map_location = {};
    m_map_object_id = u16(-1);
}

void SGameTaskObjective::ChangeMapLocation(pcstr new_map_location, u16 new_map_object_id)
{
    RemoveMapLocations(false);

    m_map_location = new_map_location;
    m_map_object_id = new_map_object_id;

    m_task_state = eTaskStateInProgress;
    TellTasksChanged();
    CreateMapLocation(false);
}

void SGameTaskObjective::ChangeStateCallback()
{
    // A step is not the task. The game's own handler (bind_stalker_ext.actor_on_task_callback)
    // takes (task, state) and compares the second argument against task.completed, so passing
    // it an objective there made every step change read as "new task" and a completed task
    // never announce itself. Steps get their own callback instead.
    Actor()->callback(GameObject::eTaskObjectiveStateChange)(GetParent(), this, GetTaskState());
}

void CGameTask::ChangeStateCallback()
{
    // the task's own state always goes out on the task callback, objectives or not
    Actor()->callback(GameObject::eTaskStateChange)(this, GetTaskState());
}

ETaskState SGameTaskObjective::UpdateState()
{
    if (m_idx == ROOT_TASK_OBJECTIVE && m_ReceiveTime != m_TimeToComplete)
    {
        if (Level().GetGameTime() > m_TimeToComplete)
        {
            return eTaskStateFail;
        }
    }

    // check fail infos
    if (CheckInfo(m_infos.fail))
        return eTaskStateFail;

    // check fail functor
    if (CheckFunctions(m_fail_functions))
        return eTaskStateFail;

    // check complete infos
    if (CheckInfo(m_infos.complete))
        return eTaskStateCompleted;

    // check complete functor
    if (CheckFunctions(m_complete_functions))
        return eTaskStateCompleted;

    return GetTaskState();
}

bool SGameTaskObjective::CheckInfo(const xr_vector<shared_str>& infos) const
{
    return !infos.empty() &&
        std::all_of(infos.begin(), infos.end(), [](const shared_str& info) { return Actor()->HasInfo(info); });
}

bool SGameTaskObjective::CheckFunctions(const task_state_functors& functions) const
{
    bool over = false;
    for (size_t i = 0; i < functions.size(); ++i) // a function may add another one
    {
        const luabind::functor<bool>& function = functions[i];
        if (function.is_valid())
            over = function(m_parent->m_ID.c_str());
        if (!over)
            return false;
    }
    return over;
}

void SGameTaskObjective::CallAllFuncs(const task_state_functors& functions)
{
    for (size_t i = 0; i < functions.size(); ++i) // a function may add another one
    {
        const luabind::functor<bool>& function = functions[i];
        if (function.is_valid())
            function(m_parent->m_ID.c_str());
    }
}

void SGameTaskObjective::SendInfo(const xr_vector<shared_str>& infos)
{
    for (const shared_str& info : infos)
        Actor()->TransferInfo(info, true);
}

void CGameTask::save(IWriter& stream)
{
    save_data(m_task_state, stream);
    save_data(m_task_type, stream);
    save_data(m_ReceiveTime, stream);
    save_data(m_FinishTime, stream);
    save_data(m_TimeToComplete, stream);
    save_data(m_timer_finish, stream);
    save_data(m_Title, stream);
    save_data(m_Description, stream);
    for (const xr_vector<shared_str>* names : {&m_function_names.complete, &m_function_names.fail,
             &m_function_names.on_complete, &m_function_names.on_fail})
        save_data(*names, stream);
    save_data(m_icon_texture_name, stream);
    save_data(m_map_hint, stream);
    save_data(m_map_location, stream);
    save_data(m_map_object_id, stream);
    save_data(m_priority, stream);
}

void CGameTask::load(IReader& stream)
{
    load_data(m_task_state, stream);
    load_data(m_task_type, stream);
    load_data(m_ReceiveTime, stream);
    load_data(m_FinishTime, stream);
    load_data(m_TimeToComplete, stream);
    load_data(m_timer_finish, stream);
    load_data(m_Title, stream);
    load_data(m_Description, stream);
    for (xr_vector<shared_str>* names : {&m_function_names.complete, &m_function_names.fail,
             &m_function_names.on_complete, &m_function_names.on_fail})
        load_data(*names, stream);
    load_data(m_icon_texture_name, stream);
    load_data(m_map_hint, stream);
    load_data(m_map_location, stream);
    load_data(m_map_object_id, stream);
    load_data(m_priority, stream);
    FindFunctions();
    CreateMapLocation(true);
}

void SGameTaskObjective::AddCompleteInfo_script(pcstr str)
{
    m_infos.complete.emplace_back(str);
    TellTasksChanged();
}
void SGameTaskObjective::AddCompleteFunc_script(pcstr str)
{
    AddFunction(m_function_names.complete, m_complete_functions, str);
}

void SGameTaskObjective::AddOnCompleteInfo_script(pcstr str) { m_infos.on_complete.emplace_back(str); }
void SGameTaskObjective::AddOnCompleteFunc_script(pcstr str)
{
    AddFunction(m_function_names.on_complete, m_on_complete_functions, str);
}

void SGameTaskObjective::AddFailInfo_script(pcstr str)
{
    m_infos.fail.emplace_back(str);
    TellTasksChanged();
}
void SGameTaskObjective::AddFailFunc_script(pcstr str)
{
    AddFunction(m_function_names.fail, m_fail_functions, str);
}

void SGameTaskObjective::AddOnFailInfo_script(pcstr str) { m_infos.on_fail.emplace_back(str); }
void SGameTaskObjective::AddOnFailFunc_script(pcstr str)
{
    AddFunction(m_function_names.on_fail, m_on_fail_functions, str);
}

void SGameTaskObjective::AddFunction(xr_vector<shared_str>& names, task_state_functors& functions, pcstr name)
{
    FindFunction(names.emplace_back(name), functions.emplace_back());
    TellTasksChanged();
}

void SGameTaskObjective::FindFunctions()
{
    const auto find = [](const xr_vector<shared_str>& names, task_state_functors& functions) {
        functions.resize(names.size());
        for (size_t i = 0; i < names.size(); ++i)
            FindFunction(names[i], functions[i]);
    };
    find(m_function_names.complete, m_complete_functions);
    find(m_function_names.fail, m_fail_functions);
    find(m_function_names.on_complete, m_on_complete_functions);
    find(m_function_names.on_fail, m_on_fail_functions);
    TellTasksChanged();
}

const TASK_ID& SGameTaskKey::task_id() const { return game_task->m_ID; }

void SGameTaskKey::save(IWriter& stream)
{
    save_data(game_task->m_ID, stream);
    game_task->save(stream);
}

void SGameTaskKey::load(IReader& stream)
{
    game_task = xr_new<CGameTask>();
    load_data(game_task->m_ID, stream);
    game_task->load(stream);
}

void SGameTaskKey::destroy() { delete_data(game_task); }

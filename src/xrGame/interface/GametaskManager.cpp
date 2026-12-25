#include "pch_script.h"
#include "level/GametaskManager.h"
#include "alife/alife_registry_wrappers.h"
#include "level/GameTask.h"
#include "object/Level.h"
#include "level/map_manager.h"
#include "alife/map_location.h"
#include "player/Actor.h"
#include "base/known_infos.h"

#include <limits>
#include "alife/alife_registry_wrapper.h"
#include "base/definitions.h"
#include "item/InventoryOwner.h"
#include "object/Screen.h"
#include "base/task_definitions.h"

TASK_ID g_active_task_id[eTaskTypeCount];

bool task_prio_pred(const SGameTaskKey& k1, const SGameTaskKey& k2)
{
    return k1.game_task->m_priority > k2.game_task->m_priority;
}

CGameTaskManager::CGameTaskManager()
{
    m_gametasks_wrapper = xr_new<CGameTaskWrapper>();
    m_gametasks_wrapper->registry().init(0); // actor's id
    m_flags.zero();
    m_flags.set(eChanged, TRUE);
    m_gametasks = nullptr;

    for (auto& taskId : g_active_task_id)
    {
        if (taskId.size())
        {
            CGameTask* t = HasGameTask(taskId, true);
            if (t)
            {
                SetActiveTask(t);
            }
        }
    }
}

CGameTaskManager::~CGameTaskManager()
{
    delete_data(m_gametasks_wrapper);
    for (auto& taskId : g_active_task_id)
        taskId = nullptr;
}

vGameTasks& CGameTaskManager::Tasks()
{
    if (!m_gametasks)
    {
        m_gametasks = &m_gametasks_wrapper->registry().objects();
#ifdef DEBUG
        Msg("m_gametasks size=%d", m_gametasks->size());
#endif // #ifdef DEBUG
    }

    return *m_gametasks;
}

const xr_vector<CGameTask*>& CGameTaskManager::InProgress()
{
    if (!m_in_progress_known)
    {
        m_in_progress.clear();
        for (const SGameTaskKey& key : Tasks())
        {
            if (key.game_task->GetTaskState() == eTaskStateInProgress)
                m_in_progress.push_back(key.game_task);
        }
        m_in_progress_known = true;
    }
    return m_in_progress;
}

CGameTask* CGameTaskManager::HasGameTask(const TASK_ID& id, bool only_inprocess)
{
    for (CGameTask* task : InProgress())
    {
        if (task->m_ID == id)
            return task;
    }
    if (only_inprocess)
        return nullptr;

    CGameTask* last = nullptr;
    for (const SGameTaskKey& key : Tasks())
    {
        if (key.task_id == id && (!last || key.game_task->m_ReceiveTime >= last->m_ReceiveTime))
            last = key.game_task;
    }
    return last;
}

CGameTask* CGameTaskManager::GiveGameTaskToActor(const TASK_ID& id,
    u32 timeToComplete, bool bCheckExisting /*= true*/, u32 timer_ttl /*= 0*/)
{
    if (bCheckExisting && HasGameTask(id, false))
        return nullptr;

    if (HasGameTask(id, true))
    {
        Msg("! task [%s] already inprocess", id.c_str());
        return nullptr;
    }

    const TaskDefinition* definition = task_definitions().find(id);
    if (!definition)
    {
        Msg("! There is no task [%s] in gameplay\\game_tasks.xml", id.size() ? id.c_str() : "");
        return nullptr;
    }
    return GiveGameTaskToActor(xr_new<CGameTask>(*definition), timeToComplete, bCheckExisting, timer_ttl);
}

CGameTask* CGameTaskManager::GiveGameTaskToActor(CGameTask* t, u32 timeToComplete, bool bCheckExisting, u32 timer_ttl)
{
    t->FindFunctions();
    // Re-giving a live task is a normal content idiom: the script mutates the task
    // it just fetched and hands it back only to refresh the PDA. Not an assert case.
    if (/* bCheckExisting &&*/ HasGameTask(t->m_ID, true))
    {
        Msg("! task [%s] already inprocess", t->m_ID.c_str());
        return nullptr;
    }

    m_flags.set(eChanged, TRUE);

    SGameTaskKey& key = Tasks().emplace_back(t->m_ID);
    key.game_task = t;
    t->m_ReceiveTime = Level().GetGameTime();
    t->m_TimeToComplete = t->m_ReceiveTime + timeToComplete * 1000; // ms
    t->m_timer_finish = t->m_ReceiveTime + timer_ttl * 1000; // ms

    std::stable_sort(Tasks().begin(), Tasks().end(), task_prio_pred);

    OnTasksChanged();
    t->OnArrived();

    if (!m_flags.test(eMultipleTasks))
        SetActiveTask(t);
    else
    {
        const ETaskType taskType = t->GetTaskType();
        CGameTask* activeTask = ActiveTask(taskType);
        if (taskType == eTaskTypeStoryline || taskType == eTaskTypeAdditional)
        {
            if ((activeTask == nullptr) || (activeTask->m_priority > t->m_priority))
            {
                SetActiveTask(t);
            }
        }
    }

    //установить флажок необходимости прочтения тасков в PDA
    screen::refresh_pda();

    t->ChangeStateCallback();

    return t;
}

void CGameTaskManager::SetTaskState(CGameTask* task, ETaskState state, TASK_OBJECTIVE_ID objective_id /*= ROOT_TASK_OBJECTIVE*/)
{
    m_flags.set(eChanged, TRUE);

    ETaskType type = eTaskTypeStoryline;
    if (m_flags.test(eMultipleTasks))
        type = task->GetTaskType();

    task->SetTaskState(state, objective_id);

    const bool isRoot      = objective_id == ROOT_TASK_OBJECTIVE;
    const bool isActiveObj = task->ActiveObjectiveIdx() == objective_id;

    if ((isRoot || !task->HasObjectiveInProgress()) && ActiveTask() == task)
    {
        g_active_task_id[type] = "";
    }
    else if (!isRoot && isActiveObj && objective_id != task->GetObjectivesCount(true))
    { // not last objective
        task->SetActiveObjective(objective_id + 1);
    }

    screen::refresh_pda();
}

void CGameTaskManager::SetTaskState(const TASK_ID& id, ETaskState state, TASK_OBJECTIVE_ID objective_id /*= ROOT_TASK_OBJECTIVE*/)
{
    const bool objectiveSpecified = objective_id != ROOT_TASK_OBJECTIVE;
    CGameTask* t = HasGameTask(id, objectiveSpecified);
    if (!t)
    {
        Msg("! actor does not has task [%s]%s", id.c_str(), objectiveSpecified ? "" : " or it is completed");
        return;
    }
    SetTaskState(t, state, objective_id);
}

void CGameTaskManager::UpdateTasks()
{
    if (Device.Paused())
        return;

    AskQuestions();

    CMapManager::Pointed pointed;
    for (int i = 0; i < eTaskTypeCount; ++i)
    {
        if (CGameTask* activeTask = ActiveTask(static_cast<ETaskType>(i)))
            pointed[i] = activeTask->LinkedMapLocation();
    }
    Level().MapManager().PointTo(pointed);

    if (m_flags.test(eChanged))
        UpdateActiveTask();
}

void CGameTaskManager::ListQuestions()
{
    xr_vector<Question> before;
    before.swap(m_questions);
    m_questions_of_round = 0;

    for (CGameTask* task : InProgress())
    {
        const TASK_OBJECTIVE_ID objectives = task->GetObjectivesCount();
        for (TASK_OBJECTIVE_ID i = 0; i < objectives; ++i)
        {
            const SGameTaskObjective& objective = task->Objective(i);
            if (objective.GetTaskState() != eTaskStateInProgress)
                continue;

            const bool has_limit = i == ROOT_TASK_OBJECTIVE && objective.m_ReceiveTime != objective.m_TimeToComplete;
            const bool by_infos = !objective.m_infos.fail.empty() || !objective.m_infos.complete.empty();
            const bool by_functions = !objective.m_fail_functions.empty() || !objective.m_complete_functions.empty();
            if (!has_limit && !by_infos && !by_functions)
                continue;

            m_questions.push_back({
                .task = task,
                .deadline = has_limit ? objective.m_TimeToComplete : std::numeric_limits<ALife::_TIME_ID>::max(),
                .place = by_functions ? m_questions_of_round++ : Question::NoPlace,
                .objective = i,
                .by_infos = by_infos,
            });
        }
    }

    // the round goes on with the objective whose turn it is, wherever that has moved, or with the first after it that is left
    const size_t next = m_round.Next();
    bool goes_on = false;
    m_round.GoOnAt(0);
    for (const Question& known : before)
    {
        const auto kept =
            std::find_if(m_questions.begin(), m_questions.end(), [&](const Question& question) { return question.SameAs(known); });
        if (kept == m_questions.end())
            continue;
        kept->is_new = known.is_new || kept->by_infos != known.by_infos ||
            (kept->place == Question::NoPlace) != (known.place == Question::NoPlace);
        if (!goes_on && known.place >= next && known.place != Question::NoPlace && kept->place != Question::NoPlace)
        {
            m_round.GoOnAt(kept->place);
            goes_on = true;
        }
    }
    m_questions_known = true;
}

void CGameTaskManager::AskQuestions()
{
    if (!m_questions_known)
        ListQuestions();
    // the infos are the actor's and the functions ask about him: without him the questions wait
    const CActor* actor = g_actor;
    if (m_questions.empty() || !actor)
        return;

    const auto infos_revision = [actor] {
        const KnownInfos* infos = actor->GetKnownInfos();
        return infos ? infos->Revision() : 0;
    };
    const u32 infos_before = infos_revision();
    const ALife::_TIME_ID now = Level().GetGameTime();

    CTimer timer;
    timer.Start();
    m_round.BeginFrame(m_questions_of_round, Device.dwTimeDelta);
    for (Question& question : m_questions)
    {
        const bool has_turn = question.place != Question::NoPlace &&
            m_round.Takes(question.place, [&timer] { return timer.GetElapsed_us(); });
        const bool has_reason = question.is_new || now > question.deadline ||
            (question.by_infos && infos_revision() != m_infos_revision);
        if (!has_turn && !has_reason)
            continue;
        question.is_new = false;

        // what the ones before it did may have ended it
        CGameTask& task = *question.task;
        if (task.GetTaskState() != eTaskStateInProgress || question.objective >= task.GetObjectivesCount() ||
            task.ObjectiveState(question.objective) != eTaskStateInProgress)
            continue;

        ++m_times_asked;
        const ETaskState state = task.Objective(question.objective).UpdateState();
        // a function that ends the objective by itself has said so to everybody already
        if (state != eTaskStateInProgress && task.ObjectiveState(question.objective) == eTaskStateInProgress)
            SetTaskState(&task, state, question.objective);
    }
    m_round.EndFrame();
    m_infos_revision = infos_before;
}

void CGameTaskManager::UpdateActiveTask()
{
    std::stable_sort(Tasks().begin(), Tasks().end(), task_prio_pred);
    OnTasksChanged();

    for (u32 i = eTaskTypeStoryline; i < eTaskTypeCount; ++i)
    {
        CGameTask* activeTask = ActiveTask(static_cast<ETaskType>(i));
        if (!activeTask && (i == eTaskTypeStoryline || m_flags.test(eMultipleTasks)))
        {
            const auto front = std::find_if(InProgress().begin(), InProgress().end(),
                [i](const CGameTask* task) { return task->GetTaskType() == static_cast<ETaskType>(i); });
            if (front != InProgress().end())
                SetActiveTask(*front);
        }
    }

    m_flags.set(eChanged, FALSE);
    ++m_actual_frame;
}

CGameTask* CGameTaskManager::ActiveTask(ETaskType type)
{
    if (type != eTaskTypeStoryline && !m_flags.test(eMultipleTasks))
        return nullptr;

    TASK_ID& t_id = g_active_task_id[type];

    if (!t_id.size())
        return nullptr;

    return HasGameTask(t_id, true);
}

void CGameTaskManager::SetActiveTask(CGameTask* task, TASK_OBJECTIVE_ID objective_id)
{
    VERIFY(task);
    if (task)
    {
        ETaskType type = eTaskTypeStoryline;
        if (m_flags.test(eMultipleTasks))
            type = task->GetTaskType();

        g_active_task_id[type] = task->m_ID;
        task->SetActiveObjective(objective_id);

        m_flags.set(eChanged, TRUE);
        task->m_read = true;
    }
}

void CGameTaskManager::SetActiveTask(CGameTask* task)
{
    SetActiveTask(task, task->ActiveObjectiveIdx());
}

void CGameTaskManager::MapLocationRelcase(const MapLocationId location)
{
    for (const SGameTaskKey& key : Tasks())
    {
        CGameTask& task = *key.game_task;
        const TASK_OBJECTIVE_ID count = task.GetObjectivesCount();
        for (TASK_OBJECTIVE_ID i = 0; i < count; ++i)
        {
            SGameTaskObjective& objective = task.Objective(i);
            if (objective.m_linked_map_location == location)
                objective.RemoveMapLocations(true);
        }
    }
}

CGameTask* CGameTaskManager::HasGameTask(const MapLocationId location, bool only_inprocess)
{
    if (!location)
        return nullptr;

    if (only_inprocess)
    {
        for (CGameTask* task : InProgress())
        {
            if (task->LinkedMapLocation() == location)
                return task;
        }
        return nullptr;
    }

    for (const SGameTaskKey& key : Tasks())
    {
        if (key.game_task->LinkedMapLocation() == location)
            return key.game_task;
    }
    return nullptr;
}

u32 CGameTaskManager::GetTaskIndex(CGameTask* t, ETaskState state, ETaskType type)
{
    if (!t)
    {
        return 0;
    }

    const vGameTasks& v = GetGameTasks();
    u32 cnt = u32(v.size());
    u32 res = 0;
    for (u32 i = 0; i < cnt; ++i)
    {
        CGameTask* gt = v[i].game_task;
        if (gt->GetTaskType() == type && gt->GetTaskState() == state)
        {
            ++res;
            if (gt == t)
            {
                return res;
            }
        }
    }
    return 0;
}

u32 CGameTaskManager::GetTaskCount(ETaskState state, ETaskType type)
{
    const vGameTasks& v = GetGameTasks();
    u32 cnt = u32(v.size());
    u32 res = 0;
    for (u32 i = 0; i < cnt; ++i)
    {
        CGameTask* gt = v[i].game_task;
        if (gt->GetTaskType() == type && gt->GetTaskState() == state)
        {
            ++res;
        }
    }
    return res;
}

void CGameTaskManager::DumpCounts()
{
    // the questions as they were last listed: a function that is being asked may be the one who wants to know
    const float seconds = Device.fTimeGlobal - m_counted_from;
    Msg("- tasks: %zu kept, %zu in progress; %zu objectives something may end, asked %.1f times a second", Tasks().size(),
        InProgress().size(), m_questions.size(), seconds > 0.f ? float(m_times_asked) / seconds : 0.f);
    m_times_asked = 0;
    m_counted_from = Device.fTimeGlobal;
}

constexpr pcstr sTaskStates[] = { "TaskStateFail", "TaskStateInProgress", "TaskStateCompleted", "TaskStateDummy" };
constexpr pcstr sTaskTypes[] = { "TaskTypeStoryline", "TaskTypeAdditional", "TaskTypeInsignificant", };
void CGameTaskManager::DumpTasks()
{
    for (const SGameTaskKey& it : GetGameTasks())
    {
        const CGameTask* gt = it.game_task;
        Msg("ID=[%s] type=[%s] state=[%s] prio=[%d] ",
            gt->m_ID.c_str(),
            sTaskTypes[gt->GetTaskType()],
            sTaskStates[gt->GetTaskState()],
            gt->m_priority);
    }
    DumpCounts();
}

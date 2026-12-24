#pragma once

#include "GameTaskDefs.h"
#include "Common/object_interfaces.h"
#include "map_location.h"
#include "task_round.h"

class CGameTaskWrapper;
class CGameTask;

// The player's tasks and what ends them. The rules mods may count on: docs/dead-air/MODDING.md, "When a task is asked
// whether it is over".
class CGameTaskManager
{
    // An objective in progress that something may end, and what may.
    struct Question
    {
        static constexpr u32 NoPlace{u32(-1)};

        CGameTask* task;
        ALife::_TIME_ID deadline; // the end of time when there is none
        u32 place; // in the round of those that functions are asked about
        TASK_OBJECTIVE_ID objective;
        bool by_infos;
        bool is_new{true};

        bool SameAs(const Question& other) const { return task == other.task && objective == other.objective; }
    };

    CGameTaskWrapper* m_gametasks_wrapper;
    vGameTasks* m_gametasks;
    enum
    {
        eChanged = (1 << 0),
        eMultipleTasks = (1 << 1),
    };
    Flags8 m_flags;
    // bumped whenever a view of the tasks has to be rebuilt; not a frame number despite the name
    u32 m_actual_frame{1};

    // Both are made of the list of the tasks, in its order, when they are next needed after a change of it.
    xr_vector<CGameTask*> m_in_progress;
    xr_vector<Question> m_questions;
    bool m_in_progress_known{};
    bool m_questions_known{};

    TaskRound m_round;
    u32 m_questions_of_round{};
    u32 m_infos_revision{};
    u32 m_times_asked{};
    float m_counted_from{};

    vGameTasks& Tasks();
    const xr_vector<CGameTask*>& InProgress();
    void ListQuestions();
    void AskQuestions();
    void UpdateActiveTask();

public:
    CGameTaskManager();
    ~CGameTaskManager();

    void AllowMultipleTask(bool allow) { m_flags.set(eMultipleTasks, allow); }

    void CleanupTasks() const
    {
        for (auto& taskId : g_active_task_id)
            taskId = nullptr;
    }

    const vGameTasks& GetGameTasks() { return Tasks(); }
    CGameTask* HasGameTask(MapLocationId location, bool only_inprocess);
    // Of the tasks given under one id that is the one in progress, else, unless only that is wanted, the last one given.
    CGameTask* HasGameTask(const TASK_ID& id, bool only_inprocess);
    CGameTask* GiveGameTaskToActor(const TASK_ID& id, u32 timeToComplete, bool bCheckExisting = true, u32 timer_ttl = 0);
    CGameTask* GiveGameTaskToActor(CGameTask* t, u32 timeToComplete, bool bCheckExisting, u32 timer_ttl);
    void SetTaskState(const TASK_ID& id, ETaskState state, TASK_OBJECTIVE_ID objective_id = ROOT_TASK_OBJECTIVE);
    void SetTaskState(CGameTask* t, ETaskState state, TASK_OBJECTIVE_ID objective_id = ROOT_TASK_OBJECTIVE);

    void UpdateTasks();
    // A task was given, began or ended, or what may end it is another.
    void OnTasksChanged()
    {
        m_in_progress_known = false;
        m_questions_known = false;
    }

    CGameTask* ActiveTask(ETaskType type = eTaskTypeStoryline);
    void SetActiveTask(CGameTask* task);
    void SetActiveTask(CGameTask* task, TASK_OBJECTIVE_ID objective_id);
    u32 ActualFrame() const { return m_actual_frame; }
    u32 GetTaskIndex(CGameTask* t, ETaskState state, ETaskType type = eTaskTypeStoryline);
    u32 GetTaskCount(ETaskState state, ETaskType type = eTaskTypeStoryline);
    void MapLocationRelcase(MapLocationId location);

    // The simulator was unloaded or loaded again: the tasks every open view points at are gone
    void ResetStorage()
    {
        m_gametasks = nullptr;
        m_in_progress.clear();
        m_questions.clear();
        OnTasksChanged();
        ++m_actual_frame;
    }
    void DumpTasks();
    // How many there are, and how often the objectives were asked since the last time this was said.
    void DumpCounts();

public:
    inline static CUIXml m_gameTaskXml;
};

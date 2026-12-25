// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/task_definitions.h"

namespace
{
Definitions<TaskDefinition> g_tasks;

ObjectiveDefinition read_objective(const shared_str& task, const XMLDocument& xml, CONST_XML_NODE node)
{
    ObjectiveDefinition objective;
    objective.text = xml.Read(node, "text", 0, nullptr);
    objective.article = xml.Read(node, "article", 0, nullptr);
    objective.spot = xml.Read(node, "map_location_type", 0, nullptr);
    objective.spot_hint = xml.ReadAttrib(node, "map_location_type", 0, "hint", nullptr);
    objective.spot_hidden = xml.ReadInt(node, "map_location_hidden", 0, 0) != 0;
    objective.story_object = xml.Read(node, "object_story_id", 0, nullptr);
    if (!objective.spot.size() != !objective.story_object.size())
        Msg("! The task [%s] has one of map_location_type and object_story_id without the other, no spot is shown", task.c_str());

    objective.infos.complete = read_texts(xml, node, "infoportion_complete");
    objective.infos.fail = read_texts(xml, node, "infoportion_fail");
    objective.infos.on_complete = read_texts(xml, node, "infoportion_set_complete");
    objective.infos.on_fail = read_texts(xml, node, "infoportion_set_fail");

    objective.functions.complete = read_texts(xml, node, "function_complete");
    objective.functions.fail = read_texts(xml, node, "function_fail");
    objective.functions.on_complete = read_texts(xml, node, "function_call_complete");
    objective.functions.on_fail = read_texts(xml, node, "function_call_fail");
    return objective;
}
} // namespace

const Definitions<TaskDefinition>& task_definitions() { return g_tasks; }

void read_tasks()
{
    read_definitions(g_tasks, {.names = "game_tasks", .tag = "game_task"},
        [](TaskDefinition& task, const XMLDocument& xml, CONST_XML_NODE node) {
            task.title = xml.Read(node, "title", 0, nullptr);
            task.priority = xml.ReadAttribInt(node, "prio", -1);
            for (CONST_XML_NODE child = node->FirstChild("objective"); child; child = child->NextSibling("objective"))
            {
                if (task.objectives.empty())
                    task.icon = xml.Read(child, "icon", 0, nullptr);
                task.objectives.push_back(read_objective(task.id, xml, child));
            }
            return true;
        });
}

void forget_tasks() { g_tasks.clear(); }

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "alife/PhraseScript.h"

#include "player/Actor.h"
#include "object/GameObject.h"
#include "base/definitions.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_engine.hpp"

#include <optional>
#include "item/InventoryOwner.h"

#ifdef DEBUG
#include "base/ai_debug.h"
#endif

namespace
{
CScriptGameObject* lua_object_of(const CGameObject* object) { return object ? object->lua_game_object() : nullptr; }

// The functions a config names. An error inside of one is reported by the engine of the scripts; the talk goes on.
template <typename... Args>
void call_named(const shared_str& name, Args... args)
{
    luabind::functor<void> function;
    if (!name.size() || !GEnv.ScriptEngine->functor(name.c_str(), function))
    {
        Msg("! Cannot find phrase dialog script function: %s, skipped", name.c_str());
        return;
    }
    try
    {
        function(args...);
    }
    catch (const std::exception&)
    {
    }
}

template <typename Answer, typename... Args>
std::optional<Answer> ask_named(pcstr what, const shared_str& name, Args... args)
{
    luabind::functor<Answer> function;
    if (!name.size() || !GEnv.ScriptEngine->functor(name.c_str(), function))
    {
        Msg("! Cannot find %s: %s", what, name.c_str());
        return std::nullopt;
    }
    try
    {
        return function(args...);
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

// Before the next call into the scripts: the string belongs to them.
shared_str text_or(const std::optional<pcstr>& answer, const shared_str& text)
{
    return answer ? shared_str(*answer) : text;
}
} // namespace

void CDialogScriptHelper::Load(const XMLDocument& xml, CONST_XML_NODE node)
{
    m_preconditions = read_texts(xml, node, "precondition");
    m_actions = read_texts(xml, node, "action");
    m_has_infos = read_texts(xml, node, "has_info");
    m_lacks_infos = read_texts(xml, node, "dont_has_info");
    m_gives_infos = read_texts(xml, node, "give_info");
    m_takes_infos = read_texts(xml, node, "disable_info");
}

// The infos are the actor's, whoever speaks.
bool CDialogScriptHelper::CheckInfos() const
{
    const auto known = [](const shared_str& info) { return Actor()->HasInfo(info); };
    return std::ranges::all_of(m_has_infos, known) && std::ranges::none_of(m_lacks_infos, known);
}

void CDialogScriptHelper::TransferInfos() const
{
    for (const shared_str& info : m_gives_infos)
        Actor()->TransferInfo(info, true);
    for (const shared_str& info : m_takes_infos)
        Actor()->TransferInfo(info, false);
}

bool CDialogScriptHelper::Precondition(
    const CGameObject* speaker, const CGameObject* listener, pcstr dialog, pcstr phrase, pcstr next) const
{
    pcstr reason = nullptr;
    if (!CheckInfos())
        reason = "the infos";
    // Without its function the phrase stays closed: its actions may hand over what only the function made sure of.
    for (const shared_str& name : m_preconditions)
    {
        if (reason)
            break;
        if (!ask_named<bool>("phrase precondition", name, lua_object_of(speaker), lua_object_of(listener), dialog, phrase, next)
                 .value_or(false))
            reason = name.c_str();
    }
#ifdef DEBUG
    if (reason && psAI_Flags.test(aiDialogs))
        Msg("dialog [%s] phrase [%s] next [%s] rejected by %s", dialog, phrase, next, reason);
#endif
    return !reason;
}

void CDialogScriptHelper::Action(const CGameObject* speaker, const CGameObject* listener, pcstr dialog, pcstr phrase) const
{
    TransferInfos();
    for (const shared_str& name : m_actions)
        call_named(name, lua_object_of(speaker), lua_object_of(listener), dialog, phrase);
}

void CDialogScriptHelper::Action(const CGameObject* owner) const
{
    for (const shared_str& name : m_actions)
        call_named(name, lua_object_of(owner), pcstr(nullptr));
    TransferInfos();
}

shared_str CDialogScriptHelper::GetScriptText(
    const shared_str& text, const CGameObject* first, const CGameObject* second, pcstr dialog, pcstr phrase) const
{
    if (!m_text.size())
        return text;
    return text_or(
        ask_named<pcstr>("phrase script text", m_text, lua_object_of(first), lua_object_of(second), dialog, phrase), text);
}

shared_str phrase_script_text(
    const shared_str& function, const shared_str& text, const CGameObject* person, pcstr dialog, pcstr phrase)
{
    return text_or(ask_named<pcstr>("phrase script text", function, lua_object_of(person), dialog, phrase), text);
}

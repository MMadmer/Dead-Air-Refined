// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "object/dialog_definitions.h"

#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "item/InventoryOwner.h"

namespace
{
constexpr int usual_goodwill = -10000;
constexpr pcstr first_phrase = "0";

struct VirtualDialog
{
    shared_str builder;
    std::shared_ptr<const DialogDefinition> dialog; // null until it is needed
};

Definitions<DialogDefinition> g_dialogs;
xr_flat_hash_map<shared_str, VirtualDialog> g_virtual_dialogs;
// Those of the files that a function makes, once they were needed: what the file says of them and the phrases.
xr_flat_hash_map<shared_str, std::shared_ptr<const DialogDefinition>> g_made_dialogs;

// The function gets the dialog and adds the phrases. Whatever becomes of it, the dialog has a phrase to begin with.
void build_dialog(DialogDefinition& dialog)
{
    luabind::functor<void> function;
    if (!dialog.builder.size() || !GEnv.ScriptEngine->functor(dialog.builder.c_str(), function))
        Msg("! dialog [%s]: init function [%s] not found", dialog.id.c_str(), dialog.builder.c_str());
    else
    {
        try
        {
            function(&dialog);
        }
        catch (const std::exception& error)
        {
            Msg("! dialog [%s]: init function [%s] failed: %s", dialog.id.c_str(), dialog.builder.c_str(), error.what());
        }
    }
    if (!dialog.phrases.find(first_phrase))
        dialog.AddPhrase("...", first_phrase, "", usual_goodwill);
}

// The function gets a dialog of its own, so the table keeps what the file says.
std::shared_ptr<const DialogDefinition> make_dialog(const DialogDefinition& of_file)
{
    const auto dialog = std::make_shared<DialogDefinition>();
    dialog->id = of_file.id;
    dialog->caption = of_file.caption;
    dialog->builder = of_file.builder;
    dialog->priority = of_file.priority;
    dialog->script = of_file.script;
    build_dialog(*dialog);
    return dialog;
}

bool read_phrases(DialogDefinition& dialog, const XMLDocument& xml, CONST_XML_NODE list)
{
    xr_vector<std::pair<CPhrase*, CONST_XML_NODE>> read;
    for (CONST_XML_NODE node = list->FirstChild("phrase"); node; node = node->NextSibling("phrase"))
    {
        const shared_str id = xml.ReadAttrib(node, "id", "");
        if (dialog.phrases.find(id))
            continue;
        CPhrase& phrase = dialog.phrases.add({.id = id,
            .text = xml.Read(node, "text", 0, ""),
            .script_text = xml.Read(node, "script_text", 0, ""),
            .goodwill = xml.ReadInt(node, "goodwill", 0, usual_goodwill),
            .ends_talk = xml.ReadInt(node, "is_final", 0, 0) == 1});
        phrase.script.Load(xml, node);
        read.emplace_back(&phrase, node);
    }

    for (const auto& [phrase, node] : read)
    {
        for (const shared_str& id : read_texts(xml, node, "next"))
        {
            if (const CPhrase* next = dialog.phrases.find(id))
                phrase->next.push_back(next);
            else
                Msg("! dialog [%s]: the phrase [%s] leads to [%s], which is not there", dialog.id.c_str(),
                    phrase->id.c_str(), id.c_str());
        }
    }

    if (dialog.phrases.find(first_phrase))
        return true;
    Msg("! dialog [%s] has no phrase [0] to begin with, it is left out", dialog.id.c_str());
    return false;
}
} // namespace

CPhrase* DialogDefinition::AddPhrase(pcstr text, pcstr phrase_id, pcstr previous_id, int goodwill)
{
    CPhrase* added = nullptr;
    CPhrase* phrase = phrases.find(phrase_id);
    if (!phrase)
        phrase = added = &phrases.add({.id = phrase_id, .text = text, .goodwill = goodwill});
    else if (phrase->text != shared_str(text))
        Msg("~ Trying to add phrase[%s] with ID[%s], but the ID is already used by phrase[%s]", text, phrase_id, phrase->text.c_str());

    if (previous_id && *previous_id)
    {
        if (CPhrase* previous = phrases.find(previous_id))
            previous->next.push_back(phrase);
        else
            Msg("! dialog [%s]: the phrase [%s] is to follow [%s], which is not there", id.c_str(), phrase_id, previous_id);
    }
    return added;
}

const Definitions<DialogDefinition>& dialog_definitions() { return g_dialogs; }

void read_dialogs()
{
    g_made_dialogs.clear();
    const DefinitionFiles files{.names = pSettings->r_string("dialogs", "files"), .tag = "dialog", .needed = true};
    read_definitions(g_dialogs, files, [](DialogDefinition& dialog, const XMLDocument& xml, CONST_XML_NODE node) {
        dialog.priority = xml.ReadAttribInt(node, "priority", 0);
        dialog.caption = xml.Read(node, "caption", 0, nullptr);
        dialog.script.Load(xml, node);
        if (CONST_XML_NODE list = node->FirstChild("phrase_list"))
            return read_phrases(dialog, xml, list);
        dialog.builder = xml.Read(node, "init_func", 0, "");
        return true;
    });
}

void forget_dialogs()
{
    g_dialogs.clear();
    xr_release(g_virtual_dialogs, g_made_dialogs);
}

std::shared_ptr<const DialogDefinition> find_dialog(const shared_str& id)
{
    if (const auto it = g_virtual_dialogs.find(id); it != g_virtual_dialogs.end())
    {
        if (it->second.dialog)
            return it->second.dialog;

        const auto dialog = std::make_shared<DialogDefinition>();
        dialog->id = id;
        dialog->builder = it->second.builder;
        build_dialog(*dialog);
        // The function may have changed what is registered.
        if (const auto still = g_virtual_dialogs.find(dialog->id); still != g_virtual_dialogs.end())
            still->second.dialog = dialog;
        return dialog;
    }

    const DialogDefinition* const dialog = dialog_definitions().find(id);
    if (!dialog)
        return nullptr;
    // The table keeps it.
    if (dialog->phrases.size())
        return {std::shared_ptr<void>(), dialog};

    if (const auto it = g_made_dialogs.find(id); it != g_made_dialogs.end())
        return it->second;
    std::shared_ptr<const DialogDefinition> made = make_dialog(*dialog);
    g_made_dialogs.insert_or_assign(made->id, made);
    return made;
}

bool register_dialog(pcstr id, pcstr builder)
{
    if (!id || !*id || !builder || !*builder)
        return false;
    g_virtual_dialogs[shared_str(id)].builder = builder;
    return true;
}

void unregister_dialog(pcstr id)
{
    if (id && *id)
        g_virtual_dialogs.erase(shared_str(id));
}

bool invalidate_dialog(pcstr id)
{
    if (!id || !*id || (g_actor && g_actor->IsTalking()))
        return false;
    const shared_str name = id;
    if (const auto it = g_virtual_dialogs.find(name); it != g_virtual_dialogs.end())
        it->second.dialog.reset();
    g_made_dialogs.erase(name);
    return true;
}

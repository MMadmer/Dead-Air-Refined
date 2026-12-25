// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife/PhraseScript.h"
#include "base/definitions.h"

#include <memory>

// The two persons of a talk say the phrases in turn.
struct CPhrase
{
    shared_str id;
    shared_str text;
    shared_str script_text; // the function that gives the text instead
    int goodwill{-10000}; // the speaker must think no worse of the other
    bool ends_talk{}; // the player is shown that the talk ends with it
    CDialogScriptHelper script;
    xr_vector<const CPhrase*> next; // the answers

    // Nothing is shown of it: the player says it without being asked.
    bool IsDummy() const { return !text.size() && !script_text.size(); }
};

// A dialog as its file or a function of the scripts makes it. A talk begins with the phrase "0".
struct DialogDefinition
{
    shared_str id;
    shared_str caption; // of the topic; the first phrase when there is none
    shared_str builder; // the function that adds the phrases when the dialog is first needed
    int priority{}; // the topics are listed from the highest
    CDialogScriptHelper script; // when the dialog is there to be begun
    Definitions<CPhrase> phrases;

    DialogDefinition() = default;
    DialogDefinition(DialogDefinition&&) = default; // the phrases stay where they are

    // The phrase becomes an answer to the previous one. Null for an id that the dialog has already: it keeps its phrase.
    CPhrase* AddPhrase(pcstr text, pcstr phrase_id, pcstr previous_id, int goodwill);
};

// The dialogs of the files, each as its file has it: one that a function makes has no phrases here.
const Definitions<DialogDefinition>& dialog_definitions();
void read_dialogs();
void forget_dialogs();

// The dialog with its phrases; null when nothing makes it.
std::shared_ptr<const DialogDefinition> find_dialog(const shared_str& id);

// A virtual dialog has no file. The function gets it and adds its phrases when it is first needed, and it goes before a
// dialog of the files with the same id. Virtual dialogs live as long as the program; the scripts register them again
// whenever they start.
bool register_dialog(pcstr id, pcstr builder);
void unregister_dialog(pcstr id);
// A dialog that a function makes, a virtual one or one of the files, is made anew when it is needed next. False, and
// nothing is done, while the actor talks.
bool invalidate_dialog(pcstr id);

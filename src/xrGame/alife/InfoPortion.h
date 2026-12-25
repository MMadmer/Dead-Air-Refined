// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife/PhraseScript.h"
#include "base/definitions.h"

// What follows when a person learns an info. A script may give an info that no file describes: nothing follows then.
struct InfoDefinition
{
    shared_str id;
    CDialogScriptHelper script;
    xr_vector<shared_str> disables; // the infos that are forgotten
    xr_vector<shared_str> articles; // the ones the actor's encyclopedia gets
    xr_vector<shared_str> outdated_articles; // and the ones it loses
    xr_vector<shared_str> tasks;
    xr_vector<shared_str> dialogs; // the topics that whoever knows the info can begin
};

const Definitions<InfoDefinition>& info_definitions();
void read_infos();
void forget_infos();

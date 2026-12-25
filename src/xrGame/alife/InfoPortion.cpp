// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/InfoPortion.h"

namespace
{
Definitions<InfoDefinition> g_infos;
}

const Definitions<InfoDefinition>& info_definitions() { return g_infos; }

void read_infos()
{
    const DefinitionFiles files{.names = pSettings->r_string("info_portions", "files"), .tag = "info_portion", .unclosed = true};
    read_definitions(g_infos, files, [](InfoDefinition& info, const XMLDocument& xml, CONST_XML_NODE node) {
        info.script.Load(xml, node);
        info.disables = read_texts(xml, node, "disable");
        info.articles = read_texts(xml, node, "article");
        info.outdated_articles = read_texts(xml, node, "article_disable");
        info.tasks = read_texts(xml, node, "task");
        info.dialogs = read_texts(xml, node, "dialog");
        return true;
    });
}

void forget_infos() { g_infos.clear(); }

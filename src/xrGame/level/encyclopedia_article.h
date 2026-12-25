// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/definitions.h"
#include "alife/encyclopedia_article_defs.h"

// An article of the encyclopedia. The engine tells the scripts of the ones the actor learns; what they say is theirs.
struct ArticleDefinition
{
    shared_str id;
    shared_str group;
    shared_str name;
    ARTICLE_DATA::EArticleType type{ARTICLE_DATA::eEncyclopediaArticle};
};

const Definitions<ArticleDefinition>& article_definitions();
void read_articles();
void forget_articles();

// Adds the article to the ones the actor knows. Null when he knows it already or no file describes it.
const ArticleDefinition* learn_article(ARTICLE_VECTOR& known, const shared_str& id);

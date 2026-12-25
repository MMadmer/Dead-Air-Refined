// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "level/encyclopedia_article.h"

#include "object/Level.h"

namespace
{
Definitions<ArticleDefinition> g_articles;

constexpr pcstr article_types[] = {"encyclopedia", "journal", "task", "info"}; // in the order of EArticleType
} // namespace

const Definitions<ArticleDefinition>& article_definitions() { return g_articles; }

void read_articles()
{
    const DefinitionFiles files{
        .names = pSettings->read_if_exists<pcstr>("encyclopedia", "files", ""), .tag = "article", .unclosed = true};
    read_definitions(g_articles, files, [](ArticleDefinition& article, const XMLDocument& xml, CONST_XML_NODE node) {
        article.group = xml.ReadAttrib(node, "group", "");
        article.name = xml.ReadAttrib(node, "name", "");

        const pcstr type = xml.ReadAttrib(node, "article_type", article_types[ARTICLE_DATA::eEncyclopediaArticle]);
        const auto it = std::ranges::find_if(article_types, [type](pcstr known) { return !xr_stricmp(known, type); });
        if (it != std::end(article_types))
            article.type = ARTICLE_DATA::EArticleType(it - std::begin(article_types));
        else
            Msg("! The article [%s] is of an unknown type [%s], it is taken for one of the encyclopedia",
                article.id.c_str(), type);
        return true;
    });
}

void forget_articles() { g_articles.clear(); }

const ArticleDefinition* learn_article(ARTICLE_VECTOR& known, const shared_str& id)
{
    if (std::ranges::find(known, id, &ARTICLE_DATA::article_id) != known.end())
        return nullptr;

    const ArticleDefinition* const article = g_articles.find(id);
    if (article)
        known.emplace_back(id, Level().GetGameTime(), article->type);
    else
        Msg("! There is no article [%s] in the encyclopedia", id.c_str());
    return article;
}

void ARTICLE_DATA::load(IReader& stream)
{
    load_data(receive_time, stream);
    load_data(article_id, stream);
    load_data(readed, stream);
    load_data(article_type, stream);
}

void ARTICLE_DATA::save(IWriter& stream)
{
    save_data(receive_time, stream);
    save_data(article_id, stream);
    save_data(readed, stream);
    save_data(article_type, stream);
}

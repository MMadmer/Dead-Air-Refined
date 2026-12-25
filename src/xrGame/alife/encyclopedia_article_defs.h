#pragma once

#include "base/alife_space.h"

#include "Common/object_interfaces.h"

struct ARTICLE_DATA : public ISerializable
{
    enum EArticleType
    {
        eEncyclopediaArticle,
        eJournalArticle,
        eTaskArticle,
        eInfoArticle
    };

    ARTICLE_DATA() = default;
    ARTICLE_DATA(shared_str id, ALife::_TIME_ID time, EArticleType articleType)
        : receive_time(time), article_id(id), article_type(articleType)
    {
    }

    void load(IReader& stream) override;
    void save(IWriter&) override;

    ALife::_TIME_ID receive_time{};
    shared_str article_id;
    bool readed{};
    EArticleType article_type{ eEncyclopediaArticle };
};

using ARTICLE_VECTOR = xr_vector<ARTICLE_DATA>;

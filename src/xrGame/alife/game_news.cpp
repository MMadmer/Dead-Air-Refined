///////////////////////////////////////////////////////////////
// game_news.cpp
// реестр новостей: новости симуляции + сюжетные
///////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/game_news.h"
#include "Common/object_broker.h"

#include "xrAICore/Navigation/game_graph.h"

void GAME_NEWS_DATA::save(IWriter& stream)
{
    save_data(m_type, stream);
    save_data(news_caption, stream);
    save_data(news_text, stream);
    save_data(receive_time, stream);
    save_data(texture_name, stream);
}

void GAME_NEWS_DATA::load(IReader& stream)
{
    load_data(m_type, stream);
    load_data(news_caption, stream);
    load_data(news_text, stream);
    load_data(receive_time, stream);
    load_data(texture_name, stream);
}

void NewsLog::Add(GAME_NEWS_DATA news)
{
    if (m_news.size() >= size_t(g_news_log->kept) + g_news_log->spare)
        Trim();
    m_news.push_back(std::move(news));
}

void NewsLog::Clear()
{
    m_first = End();
    m_news.clear();
}

size_t NewsLog::Trim()
{
    if (m_news.size() <= g_news_log->kept)
        return 0;
    const size_t forgotten = m_news.size() - g_news_log->kept;
    m_news.erase(m_news.begin(), m_news.begin() + forgotten);
    m_first += u32(forgotten);
    return forgotten;
}

const GAME_NEWS_DATA* NewsLog::Find(const u32 number) const
{
    const u32 place = number - m_first;
    return place < m_news.size() ? &m_news[place] : nullptr;
}

void NewsLog::save(IWriter& stream) { save_data(m_news, stream); }

void NewsLog::load(IReader& stream)
{
    Clear();
    load_data(m_news, stream);
}

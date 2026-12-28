#pragma once

#include "base/alife_space.h"
#include "Common/object_interfaces.h"

#define DEFAULT_NEWS_SHOW_TIME 5000

struct GAME_NEWS_DATA : public ISerializable
{
    enum eNewsType
    {
        eNews = 0,
        eTalk = 1
    } m_type{};

    virtual void load(IReader&);
    virtual void save(IWriter&);

    int show_time{ DEFAULT_NEWS_SHOW_TIME };
    shared_str news_caption;
    shared_str news_text;
    shared_str texture_name;
    ALife::_TIME_ID receive_time;

    // For the HUD at the moment it is told, and in no save: the section of the thing it is about and how many of it, or
    // how much money when there is none; less than 0: given away.
    shared_str thing;
    int count{};
};

// The newest of what the player was told, in the order it came. The number of an entry stays its own however many older
// ones are forgotten.
class NewsLog final : public ISerializable
{
public:
    // The log would grow for as long as a game is played, and every save holds the whole of it.
    static constexpr size_t Kept = 1000;
    static constexpr size_t Spare = 100; // over that; they are forgotten together

    void Add(GAME_NEWS_DATA news);
    void Clear();
    // Forgets all but the newest `Kept`; answers how many.
    size_t Trim();

    size_t Size() const { return m_news.size(); }
    u32 First() const { return m_first; }
    u32 End() const { return m_first + u32(m_news.size()); }
    // Null for one that is forgotten.
    const GAME_NEWS_DATA* Find(u32 number) const;

    void save(IWriter& stream) override;
    void load(IReader& stream) override;

private:
    xr_vector<GAME_NEWS_DATA> m_news;
    u32 m_first{};
};

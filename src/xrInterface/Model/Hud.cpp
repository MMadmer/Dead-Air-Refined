// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Hud.h"

#include "xrEngine/device.h"

namespace
{
constexpr size_t hud_news_kept = 32;
constexpr size_t hud_hits_kept = 8;
constexpr size_t hud_sounds_kept = 12;

// The rows as they are, for one more.
template <class T>
xr_vector<T> hud_rows(const ui::List<T>& list, size_t most)
{
    const auto& rows = list.Rows();
    xr_vector<T> now;
    now.reserve(rows.size() + 1);
    for (size_t i = rows.size() < most ? 0 : rows.size() + 1 - most; i < rows.size(); ++i)
        now.push_back(rows[i].value);
    return now;
}
} // namespace

namespace ui
{
Hud& hud()
{
    static Hud model;
    return model;
}

Body& body()
{
    static Body model;
    return model;
}

std::optional<HudScriptSign> script_sign(const pcstr picture)
{
    constexpr std::string_view family = "ui_ingame2_circle_";
    constexpr std::string_view degrees[] = {"_empty", "_green", "_yellow", "_orange", "_red"};
    static_assert(std::size(degrees) == HudScriptSign::Worst + 1);

    if (!picture || xr_strnicmp(picture, family.data(), family.size()) != 0)
        return std::nullopt;
    string128 low;
    xr_strcpy(low, picture + family.size());
    xr_strlwr(low);
    for (size_t degree = 0; degree < std::size(degrees); ++degree)
    {
        const std::string_view name = low;
        if (name.size() <= degrees[degree].size() || !name.ends_with(degrees[degree]))
            continue;
        low[name.size() - degrees[degree].size()] = 0;
        return HudScriptSign{low, u8(degree)};
    }
    return std::nullopt;
}

void Hud::Tell(HudNews&& came)
{
    const u32 now = Device.dwTimeContinual;
    came.told = now;
    xr_vector<HudNews> rows = hud_rows(news, hud_news_kept);

    if (came.count != 0)
    {
        for (HudNews& row : rows)
        {
            const bool same = row.kind == came.kind && (row.count < 0) == (came.count < 0) &&
                bool(row.item) == bool(came.item) && (!row.item || row.item->section == came.item->section);
            if (!same || row.count == 0 || float(now - row.told) * 0.001f > row.seconds)
                continue;
            row.count += came.count;
            row.seconds = came.seconds;
            row.told = now;
            row.time = came.time;
            news.Set(std::move(rows));
            return;
        }
    }

    came.number = ++m_number;
    rows.push_back(std::move(came));
    news.Set(std::move(rows));
}

void Hud::Hit(const Fvector& from, float lost)
{
    xr_vector<HudHit> rows = hud_rows(hits, hud_hits_kept);
    rows.push_back({++m_number, from, lost});
    hits.Set(std::move(rows));
}

void Hud::Hear(const HudSoundKind kind, const Fvector& place, const float loud)
{
    constexpr float same_place = 3.f; // metres
    constexpr u32 pause = 350;        // milliseconds
    const u32 now = Device.dwTimeContinual;
    const auto same = [&](const HudSound& sound) { return sound.kind == kind && sound.place.distance_to(place) < same_place; };
    for (const auto& row : sounds.Rows())
    {
        if (same(row.value) && now - row.value.told < pause)
            return;
    }

    xr_vector<HudSound> rows = hud_rows(sounds, hud_sounds_kept);
    std::erase_if(rows, same);
    rows.push_back({++m_number, kind, place, clampr(loud, 0.f, 1.f), now});
    sounds.Set(std::move(rows));
}

void Hud::SeenBy(u16 who, float how_well)
{
    how_well = clampr(how_well, 0.f, 1.f);
    const auto it = std::ranges::find(m_seen, who, &Watcher::who);
    if (fis_zero(how_well))
    {
        if (it != m_seen.end())
            m_seen.erase(it);
    }
    else if (it != m_seen.end())
        it->how_well = how_well;
    else
        m_seen.push_back({who, how_well});
}

float Hud::Seen() const
{
    float best = 0.f;
    for (const Watcher& watcher : m_seen)
        best = std::max(best, watcher.how_well);
    return best;
}
} // namespace ui

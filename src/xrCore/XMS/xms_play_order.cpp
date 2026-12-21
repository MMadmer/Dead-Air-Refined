// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xms_play_order.h"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <random>

namespace XMS
{
namespace
{
// A list's place: the track that played last and, for a shuffled list, the tracks this pass has played.
struct Place
{
    xr_string last;
    xr_vector<xr_string> played;
};

std::mutex s_lock;
bool s_read = false;
string_path s_file{};
// The lists, the one that played last first: the file keeps the newest ones, so the lists of modules long gone drop out.
constexpr size_t places_max = 64;
xr_vector<std::pair<xr_string, Place>> s_places;
std::minstd_rand s_random;

// A list's place, moved to the front.
Place& place_of(const xr_string& key)
{
    auto it = std::find_if(s_places.begin(), s_places.end(), [&](const auto& e) { return e.first == key; });
    if (it == s_places.begin() && it != s_places.end())
        return it->second;
    std::pair<xr_string, Place> entry{key, Place{}};
    if (it != s_places.end())
    {
        entry = std::move(*it);
        s_places.erase(it);
    }
    s_places.insert(s_places.begin(), std::move(entry));
    if (s_places.size() > places_max)
        s_places.resize(places_max);
    return s_places.front().second;
}

// One line a list, the newest first: `key|last|played|played...`. A name never holds a `|` or a line break.
void read_places()
{
    s_read = true;
    s_random.seed(GetTickCount() ^ u32(size_t(&s_places)));
    FS.update_path(s_file, "$app_data_root$", "xms_music_order.txt");
    FILE* f = fopen(s_file, "rb");
    if (!f)
        return;
    xr_string text;
    char chunk[4096];
    for (size_t n; (n = fread(chunk, 1, sizeof(chunk), f)) > 0;)
        text.append(chunk, n);
    fclose(f);
    for (size_t at = 0; at < text.size() && s_places.size() < places_max;)
    {
        size_t end = text.find('\n', at);
        if (end == xr_string::npos)
            end = text.size();
        xr_vector<xr_string> parts(1);
        for (size_t i = at; i < end; ++i)
        {
            if (text[i] == '|')
                parts.emplace_back();
            else if (text[i] != '\r')
                parts.back() += text[i];
        }
        at = end + 1;
        if (parts.size() < 2 || parts[0].empty() ||
            std::any_of(s_places.begin(), s_places.end(), [&](const auto& e) { return e.first == parts[0]; }))
            continue;
        Place p;
        p.last = parts[1];
        p.played.assign(parts.begin() + 2, parts.end());
        s_places.emplace_back(parts[0], std::move(p));
    }
}

// Written whole after every pick: a handful of lines, once a track.
void write_places()
{
    string_path temp;
    xr_sprintf(temp, "%s.new", s_file);
    FILE* f = fopen(temp, "wb");
    if (!f)
        return;
    for (const auto& [key, p] : s_places)
    {
        fprintf(f, "%s|%s", key.c_str(), p.last.c_str());
        for (const xr_string& name : p.played)
            fprintf(f, "|%s", name.c_str());
        fputc('\n', f);
    }
    const bool written = 0 == fclose(f);
    if (!written || !MoveFileExA(temp, s_file, MOVEFILE_REPLACE_EXISTING))
        DeleteFileA(temp);
}

bool plain(const xr_string& name) { return !name.empty() && name.find_first_of("|\r\n") == xr_string::npos; }

bool contains(const xr_vector<xr_string>& list, const xr_string& name)
{
    return std::find(list.begin(), list.end(), name) != list.end();
}
} // namespace

size_t NextInOrder(pcstr key, const xr_vector<OrderTrack>& tracks, bool in_order)
{
    const auto may_play = [&](size_t i) { return tracks[i].weight > 0.f && plain(tracks[i].name); };
    size_t playable = 0;
    for (size_t i = 0; i < tracks.size(); ++i)
        playable += may_play(i);
    if (!playable || !key || !*key || xr_string(key).find_first_of("|\r\n") != xr_string::npos)
    {
        for (size_t i = 0; i < tracks.size(); ++i)
            if (may_play(i))
                return i;
        return size_t(-1);
    }

    std::lock_guard<std::mutex> guard(s_lock);
    if (!s_read)
        read_places();
    Place& place = place_of(key);

    size_t picked = size_t(-1);
    if (in_order)
    {
        // the track after the one that played last; from the top when that one is gone from the list
        size_t from = 0;
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].name == place.last)
                from = i + 1;
        for (size_t step = 0; step < tracks.size() && picked == size_t(-1); ++step)
        {
            const size_t i = (from + step) % tracks.size();
            if (may_play(i))
                picked = i;
        }
        place.played.clear();
    }
    else
    {
        // what this pass has played, of the list as it is now
        place.played.erase(std::remove_if(place.played.begin(), place.played.end(),
                               [&](const xr_string& name) {
                                   return std::none_of(tracks.begin(), tracks.end(), [&](const OrderTrack& t) { return t.name == name; });
                               }),
            place.played.end());
        // a pass that played every track starts again, and its first track is not the one that has just played
        xr_string avoid;
        const auto open = [&](size_t i) {
            return may_play(i) && tracks[i].name != avoid && !contains(place.played, tracks[i].name);
        };
        size_t left = 0;
        for (size_t i = 0; i < tracks.size(); ++i)
            left += open(i);
        if (!left)
        {
            place.played.clear();
            if (playable > 1)
                avoid = place.last;
        }
        // a draw by weight among the tracks the pass has not played
        float total = 0.f;
        for (size_t i = 0; i < tracks.size(); ++i)
            total += open(i) ? tracks[i].weight : 0.f;
        float roll = std::uniform_real_distribution<float>(0.f, total)(s_random);
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            if (!open(i))
                continue;
            picked = i;
            roll -= tracks[i].weight;
            if (roll < 0.f)
                break;
        }
        if (picked != size_t(-1))
            place.played.push_back(tracks[picked].name);
    }
    if (picked != size_t(-1))
    {
        place.last = tracks[picked].name;
        write_places();
    }
    return picked;
}
} // namespace XMS

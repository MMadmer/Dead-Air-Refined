// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "LightAnimLibrary.h"
#include "env/Lightning.h"

#include "xrCore/Tuning.h"

namespace env
{
namespace
{
constexpr u32 curve_samples = 64;

// configs\engine\lightning.ltx. A pair is the least and the most of a roll.
struct Look
{
    float hidden_share, hidden_height, channel_height, farthest_cloud, lowest_sight, life_spread, heading_spread;
    Fvector2 hidden_life, hidden_pitch, deck_length;
    float deck_bend, deck_bend_height, ground_range, flattest_fall;

    void Read(const Tuning::Section& in)
    {
        in(hidden_share, "hidden_share", 0.f, 1.f);
        in(hidden_height, "hidden_height");
        in(channel_height, "channel_height");
        in(farthest_cloud, "farthest_cloud");
        in(lowest_sight, "lowest_sight", EPS);
        in(life_spread, "life_spread");
        in(heading_spread, "heading_spread");
        in(hidden_life, "hidden_life");
        in(hidden_pitch, "hidden_pitch");
        in(deck_length, "deck_length");
        in(deck_bend, "deck_bend");
        in(deck_bend_height, "deck_bend_height");
        in(ground_range, "ground_range", 0.f);
        in(flattest_fall, "flattest_fall", 0.001f, 1.f);
    }
};
const Tuning::Table<Look> g_look{"engine_lightning"};

struct Strokes
{
    Ivector2 count, pulse_count;
    Fvector2 at, width, weight, pulse_at, pulse_width;
    float brightest, most_part;

    void Read(const Tuning::Section& in)
    {
        in(count, "count", 1, Discharge::max_strokes);
        in(at, "at");
        in(width, "width");
        in(weight, "weight");
        in(brightest, "brightest");
        in(most_part, "most_part", 0.f, 1.f);
        in(pulse_count, "pulse_count", 1, Discharge::max_strokes);
        in(pulse_at, "pulse_at");
        in(pulse_width, "pulse_width");
    }
};
const Tuning::Table<Strokes> g_strokes{"engine_lightning_strokes"};

struct Channel
{
    float aside, aside_finer, middle_spread, thinner_to_ground, top_width, top_width_growth;
    int fewest_branches;
    Ivector2 branch_root;
    Fvector2 branch_length, branch_slope, branch_width;
    float branch_aside, branch_light;

    void Read(const Tuning::Section& in)
    {
        in(aside, "aside");
        in(aside_finer, "aside_finer", 0.f, 1.f);
        in(middle_spread, "middle_spread", 0.f, 0.5f);
        in(thinner_to_ground, "thinner_to_ground", 0.f, 1.f);
        in(top_width, "top_width");
        in(top_width_growth, "top_width_growth");
        in(fewest_branches, "fewest_branches", 0, Discharge::max_branches);
        in(branch_root, "branch_root", 0, Discharge::trunk_vertices - 1);
        in(branch_length, "branch_length");
        in(branch_slope, "branch_slope");
        in(branch_width, "branch_width");
        in(branch_aside, "branch_aside");
        in(branch_light, "branch_light");
    }
};
const Tuning::Table<Channel> g_channel{"engine_lightning_channel"};

struct Thunder
{
    float speed_of_sound, hidden_volume, hidden_frequency;
    Fvector2 delay;
    std::array<float, 2> higher_at, higher_volume, higher_frequency;

    void Read(const Tuning::Section& in)
    {
        in(speed_of_sound, "speed_of_sound", 1.f);
        in(hidden_volume, "hidden_volume");
        in(hidden_frequency, "hidden_frequency");
        in(delay, "delay");
        in(higher_at, "higher_at", 0.f, 0.999f);
        in(higher_volume, "higher_volume");
        in(higher_frequency, "higher_frequency");
    }
};
const Tuning::Table<Thunder> g_thunder{"engine_lightning_thunder"};

float Roll(RandomStream& dice, const Fvector2& between) { return dice.randF(between.x, between.y); }
u32 Roll(RandomStream& dice, const Ivector2& between) { return u32(dice.randI(between.x, between.y + 1)); }

float CurveLight(const CLAItem& curve, float share)
{
    const u32 color = curve.CalculateShare(share);
    return (0.299f * color_get_R(color) + 0.587f * color_get_G(color) + 0.114f * color_get_B(color)) / 255.f;
}

float StrokeLight(const Discharge::Stroke& stroke, float share)
{
    return share < stroke.at ? 0.f : stroke.weight * expf((stroke.at - share) / stroke.width);
}

// The strokes of a channel stand where the authored curve has its light, each a jump that dies away. Their light is
// scaled to leave the whole life the light of the curve, and mixed with it as far as no moment gets too bright.
void RollStrokes(RandomStream& dice, const CLAItem& curve, Discharge& now)
{
    std::array<float, curve_samples> light;
    float whole = 0.f;
    for (u32 i = 0; i < curve_samples; ++i)
        whole += light[i] = CurveLight(curve, (float(i) + 0.5f) / float(curve_samples));

    now.stroke_count = Roll(dice, g_strokes->count);
    u32 sample = 0;
    float passed = 0.f;
    for (u32 i = 0; i < now.stroke_count; ++i)
    {
        const float wanted = whole * (float(i) + Roll(dice, g_strokes->at)) / float(now.stroke_count);
        while (sample + 1 < curve_samples && passed + light[sample] < wanted)
            passed += light[sample++];
        now.strokes[i] = {float(sample) / float(curve_samples), Roll(dice, g_strokes->width),
            i ? Roll(dice, g_strokes->weight) : 1.f};
    }

    std::array<float, curve_samples> strokes{};
    float struck = 0.f;
    for (u32 i = 0; i < curve_samples; ++i)
    {
        for (u32 k = 0; k < now.stroke_count; ++k)
            strokes[i] += StrokeLight(now.strokes[k], (float(i) + 0.5f) / float(curve_samples));
        struck += light[i] * strokes[i];
    }
    if (struck <= EPS)
        return;
    now.stroke_scale = whole / struck;
    now.stroke_part = g_strokes->most_part;
    for (u32 i = 0; i < curve_samples; ++i)
        if (const float over = now.stroke_scale * strokes[i] - 1.f; over > 0.f && light[i] > 0.f)
            now.stroke_part = std::min(now.stroke_part, std::max(g_strokes->brightest / light[i] - 1.f, 0.f) / over);
}

// The flicker of a discharge in the cloud: a few narrow bells in a longer life.
void RollPulses(RandomStream& dice, Discharge& now)
{
    now.stroke_count = Roll(dice, g_strokes->pulse_count);
    for (u32 i = 0; i < now.stroke_count; ++i)
        now.strokes[i] = {Roll(dice, g_strokes->pulse_at), Roll(dice, g_strokes->pulse_width), 1.f};
}

// Where the sight line enters the deck - just inside its base for a channel to look at, in the body of it for one that
// stays there -, and a few kilometres along the deck from there, bent aside in the middle.
void RollDeck(RandomStream& dice, const Storm& storm, Discharge& now)
{
    const Fvector3 dir = now.direction;
    const float height = storm.cloud_base + storm.cloud_thickness * (now.hidden ? g_look->hidden_height : g_look->channel_height);
    const float range = clampr((height - storm.eye.y) / std::max(dir.y, g_look->lowest_sight), 0.f, g_look->farthest_cloud);
    const float heading = dice.randF(PI_MUL_2), length = Roll(dice, g_look->deck_length);
    const float bend = dice.randFs(g_look->deck_bend);
    const Fvector3 along{_sin(heading), 0.f, _cos(heading)}, side{along.z, 0.f, -along.x};
    auto& [start, middle, end] = now.deck;
    start.set(storm.eye.x + dir.x * range, height, storm.eye.z + dir.z * range);
    now.direction.sub(start, storm.eye).normalize(); // the clouds end before the horizon: a low way meets them higher
    middle.mad(start, along, length * 0.5f).mad(side, length * bend);
    middle.y += storm.cloud_thickness * g_look->deck_bend_height;
    end.mad(start, along, length);
}

// The channel as the eye has it: a place is told by how far aside it is and how far down the way, both in shares of the
// angle between the channel's ends, so it is as jagged where it is far as where it is near.
struct Sight
{
    Fvector3 eye;
    Fvector3 top_dir, ground_dir, side_dir;
    float top_distance, ground_distance;
    float angle;

    Sight(const Fvector3& eye_in, const Fvector3& top, const Fvector3& ground) : eye(eye_in)
    {
        top_dir.sub(top, eye);
        ground_dir.sub(ground, eye);
        top_distance = std::max(top_dir.magnitude(), 1.f);
        ground_distance = std::max(ground_dir.magnitude(), 1.f);
        top_dir.div(top_distance);
        ground_dir.div(ground_distance);
        angle = clampr(acosf(clampr(top_dir.dotproduct(ground_dir), -1.f, 1.f)), 0.01f, PI - 0.01f);
        side_dir.crossproduct(top_dir, ground_dir);
        if (side_dir.square_magnitude() < EPS)
            side_dir.crossproduct(top_dir, _abs(top_dir.y) < 0.9f ? Fvector3{0.f, 1.f, 0.f} : Fvector3{1.f, 0.f, 0.f});
        side_dir.normalize();
    }

    Fvector3 At(const Fvector2& place) const
    {
        const float inv_sin = 1.f / _sin(angle);
        const float of_top = _sin(angle * (1.f - place.y)) * inv_sin, of_ground = _sin(angle * place.y) * inv_sin;
        Fvector3 dir;
        dir.mul(top_dir, of_top).mad(ground_dir, of_ground).mul(_cos(place.x * angle)).mad(side_dir, _sin(place.x * angle));
        // As far as the straight line between the ends is that way.
        return Fvector3().mad(eye, dir, 1.f / (of_top / top_distance + of_ground / ground_distance));
    }
};

// The middle of every piece of a line is thrown aside, less at every finer one.
template <size_t size>
void Displace(RandomStream& dice, std::array<Fvector2, size>& line, float aside)
{
    for (size_t step = size - 1; step > 1; step /= 2, aside *= g_channel->aside_finer)
        for (size_t at = 0; at + step < size; at += step)
        {
            const Fvector2 &from = line[at], &to = line[at + step];
            const float thrown = dice.randFs(aside);
            const float middle = 0.5f + dice.randFs(g_channel->middle_spread);
            line[at + step / 2].set((from.x + to.x) * 0.5f + thrown, from.y + (to.y - from.y) * middle);
        }
}

void RollChannel(RandomStream& dice, const Storm& storm, Discharge& now)
{
    const Sight sight(storm.eye, now.deck[0], now.ground);
    Discharge::Vertex* vertex = now.channel.data();

    std::array<Fvector2, Discharge::trunk_vertices> trunk;
    trunk.front().set(0.f, 0.f);
    trunk.back().set(0.f, 1.f);
    Displace(dice, trunk, g_channel->aside);
    for (const Fvector2& place : trunk)
        *vertex++ = {sight.At(place), place.y, 1.f - g_channel->thinner_to_ground * place.y,
            std::min(g_channel->top_width + g_channel->top_width_growth * place.y, 1.f)};

    now.branch_count = Roll(dice, Ivector2{g_channel->fewest_branches, Discharge::max_branches});
    for (u32 i = 0; i < now.branch_count; ++i)
    {
        const Fvector2& root = trunk[Roll(dice, g_channel->branch_root)];
        const float length = (1.f - root.y) * Roll(dice, g_channel->branch_length);
        const float side = dice.randI(2) ? 1.f : -1.f;
        const float slope = side * Roll(dice, g_channel->branch_slope);
        std::array<Fvector2, Discharge::branch_vertices> branch;
        branch.front() = root;
        branch.back().set(root.x + slope * length, root.y + length);
        Displace(dice, branch, g_channel->branch_aside * length);
        for (u32 k = 0; k < Discharge::branch_vertices; ++k)
        {
            const float left = 1.f - float(k) / float(Discharge::branch_vertices - 1);
            *vertex++ = {sight.At(branch[k]), branch[k].y, g_channel->branch_width.x + g_channel->branch_width.y * left,
                g_channel->branch_light * left};
        }
    }
}

// The crack of the nearest end first, then the rumble of what is higher up the channel: later, deeper and quieter. The
// higher pieces come at the pace of a channel, not as late as a cloud at the end of the world would. The way through the
// air is the sound scene's: a delay here is behind the crack.
void RollThunder(const Storm& storm, const Fvector3& near_end, float distance, Discharge& now)
{
    const auto sound = [&now](const Fvector3& pos, float at, float delay, float volume, float frequency)
    {
        now.thunder[now.thunder_count++] = {pos, at, delay, volume, frequency};
    };
    if (now.hidden)
    {
        sound(near_end, distance, 0.f, g_thunder->hidden_volume, g_thunder->hidden_frequency);
        return;
    }
    sound(near_end, distance, 0.f, 1.f, 1.f);
    for (size_t i = 0; i < g_thunder->higher_at.size(); ++i)
    {
        Fvector3 way;
        way.sub(now.channel[u32(Discharge::trunk_vertices * g_thunder->higher_at[i])].pos, storm.eye);
        const float behind = std::max(way.magnitude() - distance, 0.f) / g_thunder->speed_of_sound;
        const float delay = now.thunder[now.thunder_count - 1].delay + clampr(behind, g_thunder->delay.x, g_thunder->delay.y);
        // Heard from that side of the sky, at the crack's distance: the volume says how far it is.
        sound(Fvector3().mad(storm.eye, way.normalize_safe(), distance), distance, delay, g_thunder->higher_volume[i],
            g_thunder->higher_frequency[i]);
    }
}
} // namespace

float Discharge::Light(float share) const
{
    float sum = 0.f;
    if (hidden)
    {
        for (u32 i = 0; i < stroke_count; ++i)
            sum += expf(-_sqr((share - strokes[i].at) / strokes[i].width));
        return std::min(sum, 1.f);
    }
    for (u32 i = 0; i < stroke_count; ++i)
        sum += StrokeLight(strokes[i], share);
    return 1.f + stroke_part * (stroke_scale * sum - 1.f);
}

float Discharge::Reach(float share) const { return hidden || share >= strokes[0].at ? 1.f : share / strokes[0].at; }

Discharge RollDischarge(RandomStream& dice, const Storm& storm, const CLAItem& curve, GroundRay ground)
{
    Discharge now;
    now.hidden = dice.randF() < g_look->hidden_share;
    now.life = now.hidden ? Roll(dice, g_look->hidden_life) : storm.duration * (1.f + dice.randFs(g_look->life_spread));
    // A channel stands in a wide arc about the storm's cell; what stays in the cloud is anywhere in the sky.
    const float heading = now.hidden ? dice.randF(PI_MUL_2) : storm.heading + dice.randFs(g_look->heading_spread);
    const float height = now.hidden ? Roll(dice, g_look->hidden_pitch) : dice.randF(storm.altitude.x, storm.altitude.y);
    now.direction.setHP(heading, height);

    const float distance = storm.far_plane * dice.randF(storm.near_share, storm.far_share);
    Fvector3 top;
    top.mad(storm.eye, now.direction, distance);
    RollDeck(dice, storm, now);
    if (now.hidden)
    {
        RollPulses(dice, now);
        RollThunder(storm, top, distance, now);
        return now;
    }

    Fmatrix lean;
    const float lean_x = dice.randFs(storm.tilt);
    const float turn = dice.randF(PI_MUL_2);
    const float lean_z = dice.randFs(storm.tilt);
    lean.setXYZi(lean_x, turn, lean_z);
    Fvector3 down;
    lean.transform_dir(down, {0.f, -1.f, 0.f});
    float range = storm.far_plane * g_look->ground_range;
    now.grounded = ground(top, down, range);
    // (With no ground to strike it goes down to the horizon.)
    if (!now.grounded)
        range = std::min(range, std::max(top.y - storm.eye.y, 0.f) / std::max(-down.y, g_look->flattest_fall));
    now.ground.mad(top, down, range);

    RollStrokes(dice, curve, now);
    RollChannel(dice, storm, now);
    const float to_ground = now.ground.distance_to(storm.eye);
    if (to_ground < distance)
        RollThunder(storm, now.ground, std::max(to_ground, 1.f), now);
    else
        RollThunder(storm, top, distance, now);
    return now;
}
} // namespace env

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "LightAnimLibrary.h"
#include "env/Lightning.h"

namespace env
{
namespace
{
constexpr float hidden_share = 0.4f; // of the discharges stays in the cloud
constexpr u32 curve_samples = 64;
constexpr float brightest = 1.6f; // of the authored white, at a stroke
constexpr float most_stroke_part = 0.85f;
constexpr float speed_of_sound = 343.f; // m/s
constexpr float farthest_cloud = 12000.f; // metres along the sight line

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

    now.stroke_count = u32(dice.randI(2, 5));
    u32 sample = 0;
    float passed = 0.f;
    for (u32 i = 0; i < now.stroke_count; ++i)
    {
        const float wanted = whole * (float(i) + dice.randF(0.05f, 0.45f)) / float(now.stroke_count);
        while (sample + 1 < curve_samples && passed + light[sample] < wanted)
            passed += light[sample++];
        now.strokes[i] = {float(sample) / float(curve_samples), dice.randF(0.06f, 0.14f), i ? dice.randF(0.5f, 1.f) : 1.f};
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
    now.stroke_part = most_stroke_part;
    for (u32 i = 0; i < curve_samples; ++i)
        if (const float over = now.stroke_scale * strokes[i] - 1.f; over > 0.f && light[i] > 0.f)
            now.stroke_part = std::min(now.stroke_part, std::max(brightest / light[i] - 1.f, 0.f) / over);
}

// The flicker of a discharge in the cloud: a few narrow bells in a longer life.
void RollPulses(RandomStream& dice, Discharge& now)
{
    now.stroke_count = u32(dice.randI(2, 6));
    for (u32 i = 0; i < now.stroke_count; ++i)
        now.strokes[i] = {dice.randF(0.05f, 0.95f), dice.randF(0.035f, 0.11f), 1.f};
}

// Where the sight line enters the deck - just inside its base for a channel to look at, in the body of it for one that
// stays there -, and a few kilometres along the deck from there, bent aside in the middle.
void RollDeck(RandomStream& dice, const Storm& storm, Discharge& now)
{
    const Fvector3 dir = now.direction;
    const float height = storm.cloud_base + storm.cloud_thickness * (now.hidden ? 0.4f : 0.12f);
    const float range = clampr((height - storm.eye.y) / std::max(dir.y, 0.08f), 0.f, farthest_cloud);
    const float heading = dice.randF(PI_MUL_2), length = dice.randF(1500.f, 4500.f), bend = dice.randFs(0.35f);
    const Fvector3 along{_sin(heading), 0.f, _cos(heading)}, side{along.z, 0.f, -along.x};
    auto& [start, middle, end] = now.deck;
    start.set(storm.eye.x + dir.x * range, height, storm.eye.z + dir.z * range);
    now.direction.sub(start, storm.eye).normalize(); // the clouds end before the horizon: a low way meets them higher
    middle.mad(start, along, length * 0.5f).mad(side, length * bend);
    middle.y += storm.cloud_thickness * 0.12f;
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
    for (size_t step = size - 1; step > 1; step /= 2, aside *= 0.55f)
        for (size_t at = 0; at + step < size; at += step)
        {
            const Fvector2 &from = line[at], &to = line[at + step];
            const float thrown = dice.randFs(aside);
            const float middle = 0.5f + dice.randFs(0.2f);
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
    Displace(dice, trunk, 0.14f);
    for (const Fvector2& place : trunk)
        *vertex++ = {sight.At(place), place.y, 1.f - 0.25f * place.y, std::min(0.1f + 20.f * place.y, 1.f)};

    now.branch_count = u32(dice.randI(2, Discharge::max_branches + 1));
    for (u32 i = 0; i < now.branch_count; ++i)
    {
        const Fvector2& root = trunk[u32(dice.randI(5, 44))];
        const float length = (1.f - root.y) * dice.randF(0.25f, 0.6f);
        const float side = dice.randI(2) ? 1.f : -1.f;
        const float slope = side * dice.randF(0.4f, 1.1f);
        std::array<Fvector2, Discharge::branch_vertices> branch;
        branch.front() = root;
        branch.back().set(root.x + slope * length, root.y + length);
        Displace(dice, branch, 0.2f * length);
        for (u32 k = 0; k < Discharge::branch_vertices; ++k)
        {
            const float left = 1.f - float(k) / float(Discharge::branch_vertices - 1);
            *vertex++ = {sight.At(branch[k]), branch[k].y, 0.15f + 0.45f * left, 0.6f * left};
        }
    }
}

// The crack of the nearest end first, then the rumble of what is higher up the channel: later, deeper and quieter. The
// higher pieces come at the pace of a channel, not as late as a cloud at the end of the world would. The way through the
// air is the sound scene's: a delay here is behind the crack.
void RollThunder(const Storm& storm, const Fvector3& near_end, float distance, Discharge& now)
{
    constexpr float later = 1.6f; // seconds from piece to piece at the most
    const auto sound = [&now](const Fvector3& pos, float at, float delay, float volume, float frequency)
    {
        now.thunder[now.thunder_count++] = {pos, at, delay, volume, frequency};
    };
    if (now.hidden)
    {
        sound(near_end, distance, 0.f, 0.75f, 0.7f);
        return;
    }
    sound(near_end, distance, 0.f, 1.f, 1.f);
    constexpr struct
    {
        u32 vertex;
        float volume, frequency;
    } higher[] = {{Discharge::trunk_vertices * 2 / 3, 0.45f, 0.8f}, {Discharge::trunk_vertices / 3, 0.3f, 0.65f}};
    for (const auto& piece : higher)
    {
        Fvector3 way;
        way.sub(now.channel[piece.vertex].pos, storm.eye);
        const float behind = std::max(way.magnitude() - distance, 0.f) / speed_of_sound;
        const float delay = now.thunder[now.thunder_count - 1].delay + clampr(behind, 0.25f, later);
        // Heard from that side of the sky, at the crack's distance: the volume says how far it is.
        sound(Fvector3().mad(storm.eye, way.normalize_safe(), distance), distance, delay, piece.volume, piece.frequency);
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
    now.hidden = dice.randF() < hidden_share;
    now.life = now.hidden ? dice.randF(0.6f, 1.8f) : storm.duration * (1.f + dice.randFs(0.5f));
    // A channel stands in a wide arc about the storm's cell; what stays in the cloud is anywhere in the sky.
    const float heading = now.hidden ? dice.randF(PI_MUL_2) : storm.heading + dice.randFs(0.9f);
    const float height = now.hidden ? dice.randF(0.12f, 1.1f) : dice.randF(storm.altitude.x, storm.altitude.y);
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
    float range = storm.far_plane * 2.f;
    now.grounded = ground(top, down, range);
    // (With no ground to strike it goes down to the horizon.)
    if (!now.grounded)
        range = std::min(range, std::max(top.y - storm.eye.y, 0.f) / std::max(-down.y, 0.3f));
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

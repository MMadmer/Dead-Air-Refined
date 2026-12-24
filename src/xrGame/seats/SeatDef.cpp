// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "seats/SeatDef.h"

namespace
{
constexpr pcstr role_words[]{"driver", "gunner", "passenger"};
constexpr pcstr pose_keys[]{"seat_pose", "seat_pose_left", "seat_pose_right"};
constexpr pcstr view_keys[]{"camera_first", "camera_chase", "camera_free"};
static_assert(std::size(view_keys) == SeatDef::Views && std::size(pose_keys) == SeatDef::Poses);

SeatRole role_of(const pcstr word, const pcstr section, const SeatRole otherwise)
{
    for (size_t i = 0; i < std::size(role_words); ++i)
    {
        if (!xr_strcmp(word, role_words[i]))
            return SeatRole(i);
    }
    Msg("! [%s] seat_role: '%s' is not driver, gunner or passenger", section, word);
    return otherwise;
}

xr_vector<shared_str> words_of(const pcstr list)
{
    xr_vector<shared_str> words;
    string128 word;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
    {
        if (_GetItem(list, i, word)[0])
            words.emplace_back(word);
    }
    return words;
}

// Points one after another: x, y, z, x, y, z.
xr_vector<Fvector> points_of(const pcstr list, const pcstr section)
{
    const int numbers = _GetItemCount(list);
    if (numbers % 3)
        Msg("! [%s] exit_points: a point is three numbers, and there are %d", section, numbers);

    xr_vector<Fvector> points;
    string64 number;
    for (int i = 0; i + 2 < numbers; i += 3)
    {
        const auto coordinate = [&](const int place) { return float(atof(_GetItem(list, i + place, number))); };
        const float x = coordinate(0), y = coordinate(1), z = coordinate(2);
        points.push_back({x, y, z});
    }
    return points;
}
} // namespace

void SeatDef::read(const CInifile& config, const pcstr section)
{
    const auto word = [&](const pcstr key, shared_str& value) {
        if (config.line_exist(section, key))
            value = config.r_string(section, key);
    };
    const auto point = [&](const pcstr key, Fvector& value) {
        const bool said = config.line_exist(section, key);
        if (said)
            value = config.r_fvector3(section, key);
        return said;
    };

    if (config.line_exist(section, "seat_role"))
        role = role_of(config.r_string(section, "seat_role"), section, role);

    if (config.line_exist(section, "seat_bone"))
    {
        bone = config.r_string(section, "seat_bone");
        placed = true;
    }
    placed |= point("seat_offset", offset);
    if (point("seat_angle", angle))
    {
        angle.mul(PI / 180.f);
        placed = true;
    }
    config.read_if_exists(shown, section, "seat_shown");
    for (size_t i = 0; i < Poses; ++i)
    {
        if (config.line_exist(section, pose_keys[i]))
            poses[i] = words_of(config.r_string(section, pose_keys[i]));
    }

    config.read_if_exists(allow_weapon, section, "allow_weapon");
    config.read_if_exists(lock_enter, section, "lock_enter");
    config.read_if_exists(lock_exit, section, "lock_exit");
    word("use_action_hint", hint);

    for (size_t i = 0; i < Views; ++i)
        word(view_keys[i], cameras[i]);
    word("camera_bone", camera_bone);
    point("camera_pos", camera_pos);
    point("camera_angle", camera_angle);

    if (config.line_exist(section, "exit_points"))
        exits = points_of(config.r_string(section, "exit_points"), section);
    // One point; a zero says nothing.
    if (Fvector exit; point("exit_pos", exit) && !fis_zero(exit.square_magnitude()))
        exits.insert(exits.begin(), exit);
}

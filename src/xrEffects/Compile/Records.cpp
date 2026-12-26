// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Compiler.h"

namespace effects
{
namespace
{
constexpr Standard sprites[]{
    {"record.position", types::vec3, {}},
    {"record.along", types::vec3, {}},  // half of the sprite's width, as a way in the world
    {"record.across", types::vec3, {}}, // and of its height
    {"record.color", types::vec4, {1, 1, 1, 1}},
    {"record.frame", types::number, {}},
    {"record.uv", types::vec4, {0, 0, 1, 1}}, // where the texture begins and how much of it there is
    {"record.material", types::vec4, {}},
    {"record.velocity", types::vec3, {}}, // in the world, a second
};
constexpr Standard ribbon[]{
    {"record.position", types::vec3, {}},
    {"record.width", types::number, {1}},
    {"record.color", types::vec4, {1, 1, 1, 1}},
    {"record.facing", types::vec3, {}}, // none: the eye,
    {"record.twist", types::number, {}},
    {"record.ribbon", types::whole, {}},
    {"record.order", types::number, {}},
    {"record.along", types::number, {}}, // the texture's own way, when it does not follow the length
    {"record.material", types::vec4, {}},
};
constexpr Standard mesh[]{
    {"record.position", types::vec3, {}},
    {"record.orientation", types::vec4, {0, 0, 0, 1}},
    {"record.scale", types::vec3, {1, 1, 1}},
    {"record.color", types::vec4, {1, 1, 1, 1}},
    {"record.mesh", types::whole, {}},
    {"record.frame", types::number, {}},
    {"record.velocity", types::vec3, {}},
    {"record.material", types::vec4, {}},
    {"record.motion", types::number, {}}, // which of the motions of the renderer, and how many seconds it has gone
    {"record.phase", types::number, {}},
};
constexpr Standard light[]{
    {"record.position", types::vec3, {}},
    {"record.color", types::vec3, {1, 1, 1}},
    {"record.radius", types::number, {1}},
    {"record.falloff", types::number, {1}},
    {"record.volumetric", types::number, {}},
};
constexpr Standard decal[]{
    {"record.position", types::vec3, {}},
    {"record.orientation", types::vec4, {0, 0, 0, 1}},
    {"record.size", types::vec3, {1, 1, 1}},
    {"record.color", types::vec4, {1, 1, 1, 1}},
    {"record.frame", types::number, {}},
    {"record.material", types::vec4, {}},
};
constexpr Standard volume[]{
    {"record.position", types::vec3, {}},
    {"record.radius", types::number, {1}},
    {"record.color", types::vec4, {1, 1, 1, 1}},
    {"record.glow", types::vec3, {}},
    {"record.falloff", types::number, {1}},
};
constexpr Standard field[]{
    {"record.glow", types::vec3, {}},      // of a metre
    {"record.density", types::number, {}}, // the share of the light that is lost in a metre, as an exponent
    {"record.color", types::vec4, {1, 1, 1, 1}},
};
constexpr Standard sheet[]{
    {"record.position", types::vec3, {}},
    {"record.color", types::vec4, {1, 1, 1, 1}}, // a hole where the last one is nothing
    {"record.uv", types::vec2, {}},
    {"record.material", types::vec2, {}},
};
} // namespace

std::span<const Standard> record_of(const Shown shown)
{
    switch (shown)
    {
    case Shown::Sprites: return sprites;
    case Shown::Ribbon: return ribbon;
    case Shown::Mesh: return mesh;
    case Shown::Light: return light;
    case Shown::Decal: return decal;
    case Shown::Volume: return volume;
    case Shown::Field: return field;
    case Shown::Sheet: return sheet;
    }
    return {};
}
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What can be asked about the effects that play, for the window that shows how they do. Nothing here is kept up to date
// from frame to frame: it is gathered when it is asked for.
#pragma once

#include "Player.h"

namespace effects
{
// How an effect does, all of its instances together.
struct Standing
{
    std::string_view name;
    u32 instances = 0, visible = 0, asleep = 0;
    u32 particles = 0, on_card = 0;
    float milliseconds = 0; // of all processors, smoothed
};

struct EmitterView
{
    std::string_view name;
    bool on_card;
    u32 living, born, most;
};

struct InstanceView
{
    Handle handle;
    Placement place;
    Box bounds;
    float distance;
    bool is_visible, asleep, stopping;
    std::vector<EmitterView> emitters;
};

// An attribute over all particles of an emitter that lives on the processor.
struct AttributeView
{
    std::string_view name;
    Type type;
    std::array<float, 4> least{}, mean{}, greatest{};
};

class Inspector
{
    const Player& m_player;

public:
    explicit Inspector(const Player& player) : m_player(player) {}

    // Those that play, the dearest first.
    std::vector<Standing> standings() const;
    // The instances of an effect, the nearest first.
    std::vector<InstanceView> instances(std::string_view effect) const;
    std::vector<AttributeView> attributes(Handle handle, u32 emitter) const;
};
} // namespace effects

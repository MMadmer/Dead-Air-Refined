// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/Platform/AviFrames.h"
#include "xrEngine/VideoTexels.h"

#include <algorithm>
#include <cmath>

namespace Platform
{
struct AviFrames::State
{
    VideoPicture film;
    u32 width{}, height{}, count{};
    double rate{25.};
    s64 shown{-1};
    xr_vector<u32> picture;

    // One more frame of the file, or false at its end and for one that does not decode.
    bool step()
    {
        if (film.next() != VideoStep::Next || film.width() != width || film.height() != height)
            return false;
        ++shown;
        return true;
    }
};

AviFrames::AviFrames() : m_state(std::make_unique<State>()) {}
AviFrames::~AviFrames() = default;

bool AviFrames::open(const FileBytes& file)
{
    State& state = *m_state;
    if (!state.film.open(file))
        return false;
    state.width = state.film.width();
    state.height = state.film.height();
    if (!state.width || !state.height || state.width > VideoTexels::LARGEST || state.height > VideoTexels::LARGEST)
        return false;
    // The file says how long it is, its second frame how long one lasts.
    if (state.step() && state.step() && state.film.time() > 0.)
        state.rate = 1. / state.film.time();
    if (state.shown < 0)
        return false;
    state.count = std::max(u32(std::lround(state.film.length() * state.rate)), u32(state.shown) + 1);
    state.picture.assign(size_t(state.width) * state.height, 0);
    return true;
}

u32 AviFrames::width() const { return m_state->width; }
u32 AviFrames::height() const { return m_state->height; }
u32 AviFrames::count() const { return m_state->count; }
double AviFrames::rate() const { return m_state->rate; }
u32* AviFrames::pixels() const { return m_state->picture.data(); }

void AviFrames::show(const u32 frame)
{
    State& state = *m_state;
    if (frame < state.shown)
    {
        if (!state.film.rewind())
            return;
        state.shown = -1;
    }
    while (state.shown < frame)
        if (!state.step())
            return;
    if (!state.film.copy(state.picture.data()))
        return;
    // The other way up, and with B where R is.
    for (u32 top = 0, bottom = state.height - 1; top < bottom; ++top, --bottom)
        std::swap_ranges(state.picture.data() + size_t(top) * state.width, state.picture.data() + size_t(top + 1) * state.width,
            state.picture.data() + size_t(bottom) * state.width);
    for (u32& pixel : state.picture)
        pixel = (pixel & 0xff00ff00) | (pixel & 0xff) << 16 | (pixel >> 16 & 0xff);
}
} // namespace Platform

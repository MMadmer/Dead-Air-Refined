// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrSound/Sound.h"
#include "xrCore/AnyButLast.h"

#include <memory>
#include "xrEngine/Feel_Touch.h"

// What a loud sound is heard as beside its own recording, by how far it is and what place it is made in: what is left
// of it far away, what the open country answers. One for all sounds of a kind, a section of dead_air_x64_sounds.ltx.
class CSoundLayers
{
public:
    // Where a sound is made, for the one who hears it.
    struct Place
    {
        float distance{};
        float open_sky{ 1.f }; // the share of the sky over it

        explicit Place(const Fvector& at);
    };

    // What of the sound's own recording is heard.
    struct Own
    {
        float gain{ 1.f };
        SoundPart part;
    };

    // Null when there is no such section. The table is read when the first is asked for, and kept with all that were.
    [[nodiscard]] static std::shared_ptr<const CSoundLayers> get(pcstr name);
    // With the level; whoever has layers keeps his.
    static void forget();

    [[nodiscard]] Own own(const Place& place) const;
    // `length` is of the sound's own recording. `echoed` is when it was last answered: a burst is one sound to the
    // country round it.
    void play(const Place& place, const Fvector& at, bool in_hands, float length, float& echoed) const;

private:
    struct Recording
    {
        mutable ref_sound sound;
        SoundPart part;
    };

    struct Layer
    {
        Fvector2 comes{}, goes{ flt_max, flt_max }; // metres: silent up to, whole from; whole up to, silent from
        Fvector2 range{}; // metres: as loud as recorded within, not heard beyond
        Fvector2 instead_of{}; // seconds: of a recording of its own that long there is all of it, and nothing
        float gain{ 1.f };
        bool echo{};
        xr_vector<Recording> recordings;
        AnyButLast takes;
    };

    Fvector2 m_goes{ flt_max, flt_max };
    float m_indoors{};
    xr_vector<Layer> m_layers;

    void load(const CInifile& ini, pcstr section);
};

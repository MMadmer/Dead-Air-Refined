// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a recording is like, in numbers: loudness by EBU R 128 (ITU-R BS.1770), the true peak, the level of every
// channel over time and by octaves, when sounds start. Levels are in decibels of the full scale.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace sound_check
{
constexpr float SILENCE = -120.f;

struct Recording
{
    unsigned rate{48000};
    unsigned channels{2};
    std::vector<float> samples; // interleaved

    size_t frames() const { return samples.size() / channels; }
    double seconds() const { return double(frames()) / rate; }
};

enum class Speaker : unsigned char
{
    FrontLeft,
    FrontRight,
    Center,
    Bass,
    BackLeft,
    BackRight,
    SideLeft,
    SideRight,
};

// The speakers in the order of a recording's channels: two, four, six (5.1) or eight (7.1) of them; one is mono.
const std::vector<Speaker>& speakers(unsigned channels);
const char* speaker_name(Speaker speaker);

struct Channel
{
    static constexpr std::array<float, 10> OCTAVES{31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

    float level{SILENCE};
    float true_peak{SILENCE};
    std::array<float, OCTAVES.size()> octaves{};
};

struct Measurement
{
    float loudness{SILENCE}; // LUFS, of the whole with its pauses left out
    float loudest{SILENCE};  // LUFS, of the loudest 400 ms
    float true_peak{SILENCE};
    std::vector<Channel> channels;
    std::vector<double> onsets; // seconds
};

Measurement measure(const Recording& recording);
// The level of one channel, or of all with -1, between two times.
float level(const Recording& recording, double from, double to, int channel = -1);
// How often a second a channel, the first one with -1, swings: the pitch of a pure tone.
float pitch(const Recording& recording, double from, double to, int channel = -1);
// The largest step between two neighbouring samples of any channel between two times: a click stands out of it.
float largest_step(const Recording& recording, double from, double to);

std::string text(const Measurement& measurement, const Recording& recording);
// 32-bit float, with its speakers named.
bool write_wave(const std::string& path, const Recording& recording);
} // namespace sound_check
